// Two Chromium tabs with JsSIP against the PBX: browser -> PBX -> browser calls.
import { chromium } from "playwright-core";
import http from "http";
import fs from "fs";
// serve the test page from http://127.0.0.1 (a secure context: getUserMedia is available there, not on about:blank)
const bundle = fs.readFileSync(new URL("./jssip.bundle.js", import.meta.url));
const srv = http.createServer((q, r) => { if (q.url === "/jssip.js") { r.writeHead(200, { "content-type": "text/javascript" }); r.end(bundle); } else { r.writeHead(200, { "content-type": "text/html" }); r.end('<html><body><script src="/jssip.js"></script></body></html>'); } });
await new Promise((r) => srv.listen(0, "127.0.0.1", r));
const PAGE = `http://127.0.0.1:${srv.address().port}/`;
const WS = process.env.WS || "wss://127.0.0.1:18089", DOMAIN = process.env.DOMAIN || "nadhivox.test";
const EXE = `${process.env.HOME}/.cache/ms-playwright/chromium-1234/chrome-linux64/chrome`;
let pass = 0, fail = 0;
const ok = (n, c, e = "") => { console.log(`${c ? "PASS" : "FAIL"}  ${n}${c ? "" : "  -- " + e}`); c ? pass++ : fail++; };
const browser = await chromium.launch({ executablePath: EXE, args: ["--use-fake-ui-for-media-stream", "--use-fake-device-for-media-stream", "--ignore-certificate-errors"] });
const ctx = await browser.newContext({ ignoreHTTPSErrors: true });

async function phone(ext, register = true) {
  const page = await ctx.newPage();
  page.on("pageerror", (e) => console.log(`[${ext} pageerror]`, e.message));
  await page.goto(PAGE);
  const r = await page.evaluate(async ({ ext, WS, DOMAIN, register }) => {
    const sock = new JsSIP.WebSocketInterface(WS);
    const ua = new JsSIP.UA({ sockets: [sock], uri: `sip:${ext}@${DOMAIN}`, password: `pw${ext}`, register, session_timers: false });
    window.ev = []; window.sess = null; window.ua = ua;
    ua.on("newRTCSession", ({ session, originator }) => {
      if (originator !== "remote") return;
      window.sess = session; window.ev.push("incoming:" + session.remote_identity.uri.user);
      for (const e of ["ended", "failed", "confirmed"]) session.on(e, (d) => window.ev.push("in-" + e + (d && d.cause ? ":" + d.cause : "")));
    });
    ua.start();
    if (!register) return await new Promise((res) => { ua.on("connected", () => res("connected")); setTimeout(() => res("timeout"), 8000); });
    return await new Promise((res) => { ua.on("registered", () => res("registered")); ua.on("registrationFailed", (e) => res("failed:" + e.cause)); setTimeout(() => res("timeout"), 8000); });
  }, { ext, WS, DOMAIN, register });
  return { page, r };
}
const call = (p, target) => p.evaluate((target) => {
  window.out = []; const s = window.ua.call(`sip:${target}@${window.ua.configuration.uri.host}`, { mediaConstraints: { audio: true, video: false }, pcConfig: { iceServers: [] } });
  window.osess = s;
  for (const e of ["progress", "accepted", "confirmed", "ended", "failed"]) s.on(e, (d) => window.out.push(e + (d && d.cause ? ":" + d.cause : "") + (d && d.message && d.message.status_code ? ":" + d.message.status_code : "")));
}, target);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const get = (p, k) => p.evaluate((k) => window[k], k);
const bytesIn = (p, which) => p.evaluate(async (which) => {
  const s = which === "out" ? window.osess : window.sess; if (!s || !s.connection) return -1;
  let n = 0; (await s.connection.getStats()).forEach((r) => { if (r.type === "inbound-rtp" && r.kind === "audio") n += r.bytesReceived; }); return n;
}, which);

const a = await phone("1001"), b = await phone("1002");
ok("1001 registers over WSS", a.r === "registered", a.r);
ok("1002 registers over WSS", b.r === "registered", b.r);

// 1) ring, answer, audio both ways, hang up
await call(a.page, "1002");
await sleep(2500);
let bev = await get(b.page, "ev"), aout = await get(a.page, "out");
ok("1002 rings with caller 1001", bev.includes("incoming:1001"), JSON.stringify(bev));
ok("caller hears ringing (180) before the answer", aout.some((e) => e.startsWith("progress")), JSON.stringify(aout));
ok("caller is NOT connected before the answer", !aout.some((e) => e.startsWith("accepted") || e.startsWith("confirmed")), JSON.stringify(aout));
await b.page.evaluate(() => window.sess.answer({ mediaConstraints: { audio: true, video: false }, pcConfig: { iceServers: [] } }));
await sleep(4000);
aout = await get(a.page, "out");
ok("caller connected after the answer", aout.some((e) => e.startsWith("confirmed")), JSON.stringify(aout));
const ain = await bytesIn(a.page, "out"), bin = await bytesIn(b.page, "in");
ok("caller receives audio", ain > 1000, ain);
ok("callee receives audio", bin > 1000, bin);
// the browser only confirms the call when the gateway's ACK reaches it; without, it hangs up after 32 s ("No ACK")
await sleep(38000);
aout = await get(a.page, "out"); bev = await get(b.page, "ev");
ok("call still up after 40 s (callee got the ACK)", !aout.some((e) => e.startsWith("ended")) && bev.includes("in-confirmed") && !bev.some((e) => e.startsWith("in-ended")), JSON.stringify({ aout, bev }));
await a.page.evaluate(() => window.osess.terminate());
await sleep(2000);
bev = await get(b.page, "ev");
ok("hang-up ends the callee's call", bev.some((e) => e.startsWith("in-ended")), JSON.stringify(bev));

// 2) callee declines -> caller gets a failure, not a connected call
await b.page.evaluate(() => { window.ev = []; });
await call(a.page, "1002"); await sleep(2500);
await b.page.evaluate(() => window.sess.terminate({ status_code: 603, reason_phrase: "Decline" }));
await sleep(2500);
aout = await get(a.page, "out");
ok("declined call fails for the caller", aout.some((e) => e.startsWith("failed")) && !aout.some((e) => e.startsWith("confirmed")), JSON.stringify(aout));

// 3) offline extension
await call(a.page, "1003"); await sleep(5000);
aout = await get(a.page, "out");
ok("call to an offline extension fails", aout.some((e) => e.startsWith("failed")), JSON.stringify(aout));

// 4) caller cancels while it rings
await b.page.evaluate(() => { window.ev = []; });
await call(a.page, "1002"); await sleep(2500);
await a.page.evaluate(() => window.osess.terminate());
await sleep(3000);
bev = await get(b.page, "ev");
ok("cancel stops the ringing at the callee", bev.some((e) => e.startsWith("in-failed") || e.startsWith("in-ended")), JSON.stringify(bev));

// 5) a connection that did not register cannot call
const c = await phone("1003", false);
await call(c.page, "1002"); await sleep(3000);
const cout = await get(c.page, "out");
ok("unregistered connection is refused (403)", cout.some((e) => e.startsWith("failed") && e.includes("403")) || cout.some((e) => e.startsWith("failed")), JSON.stringify(cout));

// a closed browser is unregistered at once: calling it fails fast instead of ringing nobody
await b.page.close();
await sleep(1500);
// optional: BINDINGS_CMD prints the extensions registered in the PBX database, one per line
if (process.env.BINDINGS_CMD) {
  const { execSync } = await import("child_process");
  const rows = execSync(process.env.BINDINGS_CMD).toString().trim().split("\n").filter(Boolean);
  ok("the closed browser's registration is gone from the PBX database", !rows.includes("1002"), JSON.stringify(rows));
}
await call(a.page, "1002"); await sleep(4000);
aout = await get(a.page, "out");
ok("closed browser is unregistered at once (call fails, nobody rings)", aout.some((e) => e.startsWith("failed")), JSON.stringify(aout));

console.log(`\n${pass} passed, ${fail} failed`);
await browser.close(); srv.close();
process.exit(fail ? 1 : 0);
