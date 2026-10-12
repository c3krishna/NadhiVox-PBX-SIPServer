"use strict";
/* NadhiVox PBX console. Platform owner: every tenant (switcher in the top bar). Tenant admin: their tenant only - the
   server enforces that; this page only hides what a role cannot use. Data is always set as text, never as HTML. */

const root = document.getElementById("app");
const state = { me: null, tenants: [], scope: "", page: "overview", navOpen: false };

/* ---------- helpers ---------- */
function h(tag, attrs, ...children) {
  const el = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs || {})) {
    if (v === null || v === undefined || v === false) continue;
    if (k === "class") el.className = v;
    else if (k.startsWith("on")) el.addEventListener(k.slice(2), v);
    else if (k === "value") el.value = v;
    else if (k === "checked") el.checked = Boolean(v);
    else el.setAttribute(k, v === true ? "" : v);
  }
  for (const c of children.flat(Infinity)) {
    if (c === null || c === undefined || c === false) continue;
    el.append(c instanceof Node ? c : document.createTextNode(String(c)));
  }
  return el;
}
const ICONS = {
  overview: "M3 13h8V3H3v10zm0 8h8v-6H3v6zm10 0h8V11h-8v10zm0-18v6h8V3h-8z",
  extensions: "M6.6 10.8a15.1 15.1 0 0 0 6.6 6.6l2.2-2.2a1 1 0 0 1 1-.25 11.4 11.4 0 0 0 3.6.57 1 1 0 0 1 1 1V20a1 1 0 0 1-1 1A17 17 0 0 1 3 4a1 1 0 0 1 1-1h3.5a1 1 0 0 1 1 1c0 1.25.2 2.45.57 3.57a1 1 0 0 1-.25 1L6.6 10.8z",
  dids: "M4 7h16M4 12h16M4 17h10",
  trunks: "M4 6h16v4H4zM4 14h16v4H4zM8 8h.01M8 16h.01",
  ivr: "M12 3v18M5 8h14M7 16h10",
  voicebots: "M12 2a3 3 0 0 1 3 3v6a3 3 0 0 1-6 0V5a3 3 0 0 1 3-3zM19 10v1a7 7 0 0 1-14 0v-1M12 18v4",
  voicemail: "M6 15a3 3 0 1 1 0-6 3 3 0 0 1 0 6zm12 0a3 3 0 1 1 0-6 3 3 0 0 1 0 6zM6 15h12",
  live: "M2 12h4l3-8 4 16 3-8h6",
  calls: "M4 4h16v16H4zM8 9h8M8 13h8M8 17h5",
  webhooks: "M10 13a5 5 0 0 0 7.5.5l3-3a5 5 0 0 0-7-7l-1.7 1.7M14 11a5 5 0 0 0-7.5-.5l-3 3a5 5 0 0 0 7 7l1.7-1.7",
  admins: "M16 21v-2a4 4 0 0 0-4-4H6a4 4 0 0 0-4 4v2M9 11a4 4 0 1 0 0-8 4 4 0 0 0 0 8zM22 21v-2a4 4 0 0 0-3-3.9M16 3.1a4 4 0 0 1 0 7.8",
  tenants: "M3 21h18M5 21V7l7-4 7 4v14M9 9h1M14 9h1M9 13h1M14 13h1M9 17h1M14 17h1",
  settings: "M12 15a3 3 0 1 0 0-6 3 3 0 0 0 0 6zM19.4 15a1.7 1.7 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.8-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.8.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.8 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.8l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.8.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.8-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.8V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1z",
  audit: "M9 11l3 3L22 4M21 12v7a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h11",
  menu: "M3 6h18M3 12h18M3 18h18",
};
function icon(name) {
  const ns = "http://www.w3.org/2000/svg";
  const svg = document.createElementNS(ns, "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  svg.setAttribute("fill", "none");
  svg.setAttribute("stroke", "currentColor");
  svg.setAttribute("stroke-width", "1.8");
  svg.setAttribute("stroke-linecap", "round");
  svg.setAttribute("stroke-linejoin", "round");
  svg.setAttribute("aria-hidden", "true");
  const p = document.createElementNS(ns, "path");
  p.setAttribute("d", ICONS[name] || ICONS.overview);
  svg.append(p);
  return svg;
}

class ApiError extends Error { constructor(status, message) { super(message); this.status = status; } }
async function api(path, opts = {}) {
  const method = opts.method || "GET";
  const headers = { Accept: "application/json" };
  if (method !== "GET") { headers["X-PBX-Admin"] = "1"; headers["Content-Type"] = "application/json"; }
  const res = await fetch(path, { method, headers, credentials: "same-origin", body: opts.body ? JSON.stringify(opts.body) : undefined });
  let data = null;
  try { data = await res.json(); } catch { /* empty */ }
  if (!res.ok) {
    const detail = data && data.detail;
    const msg = typeof detail === "string" ? detail : Array.isArray(detail) ? detail.map((d) => d.msg).join("; ") : `Request failed (${res.status})`;
    if (res.status === 401 && !opts.quiet401 && state.me) { state.me = null; renderLogin("Your session ended. Sign in again."); }
    throw new ApiError(res.status, msg);
  }
  return data;
}
const isPlatform = () => state.me && state.me.role !== "tenant_admin";
function scoped(path) {
  if (!isPlatform() || !state.scope) return path;
  return path + (path.includes("?") ? "&" : "?") + "tenant_id=" + encodeURIComponent(state.scope);
}
function tenantName(id) { const t = state.tenants.find((x) => x.tenant_id === id); return t ? t.tenant_name : `#${id}`; }
function fmtTime(v) { if (!v) return "—"; const d = new Date(v); return isNaN(d) ? String(v) : d.toLocaleString(); }
function initials(s) { return (s || "?").split(/[\s@.]+/).filter(Boolean).slice(0, 2).map((x) => x[0].toUpperCase()).join(""); }
function pill(text, kind) { return h("span", { class: `pill ${kind || ""}` }, text); }
let toastTimer = null;
function toast(msg, bad) {
  document.querySelectorAll(".toast").forEach((t) => t.remove());
  const t = h("div", { class: `toast ${bad ? "bad" : ""}`, role: "status" }, msg);
  document.body.append(t);
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.remove(), 4000);
}

/* ---------- dialogs and drawers ---------- */
function closeOverlays() { document.querySelectorAll(".overlay").forEach((o) => o.remove()); }
function onEsc(e) { if (e.key === "Escape") closeOverlays(); }
document.addEventListener("keydown", onEsc);
// one handler closes any open account menu on an outside click
document.addEventListener("click", () => document.querySelectorAll(".menu-pop").forEach((m) => { m.hidden = true; }));

function field(f, values) {
  const id = `f_${f.name}`;
  const v = values[f.name] !== undefined ? values[f.name] : f.value;
  if (f.type === "checkbox") return h("label", { class: "check" }, h("input", { type: "checkbox", id, name: f.name, checked: Boolean(v) }), f.label);
  let input;
  if (f.type === "select" || f.type === "tenant") {
    const opts = f.type === "tenant" ? state.tenants.map((t) => [t.tenant_id, `${t.tenant_name} (${t.sip_domain})`]) : f.options;
    input = h("select", { id, name: f.name, required: f.required }, opts.map(([val, label]) => h("option", { value: val, selected: String(val) === String(v ?? "") ? "selected" : null }, label)));
  } else if (f.type === "textarea") {
    input = h("textarea", { id, name: f.name, rows: f.rows || 5, placeholder: f.placeholder || "" });
    input.value = v ?? "";
  } else {
    input = h("input", { id, name: f.name, type: f.type || "text", value: v ?? "", placeholder: f.placeholder || "", required: f.required, autocomplete: f.autocomplete || "off", inputmode: f.inputmode || null, min: f.min ?? null });
  }
  return h("label", { class: "field", for: id }, h("span", {}, f.label), input, f.help ? h("small", {}, f.help) : null);
}
function readForm(form, fields) {
  const out = {};
  for (const f of fields) {
    const el = form.elements[f.name];
    if (!el) continue;
    if (f.type === "checkbox") out[f.name] = el.checked;
    else if (f.type === "number" || f.type === "tenant") out[f.name] = el.value === "" ? null : Number(el.value);
    else out[f.name] = el.value.trim();
  }
  return out;
}
function openForm({ title, fields, values = {}, submitLabel = "Save", onSubmit, intro }) {
  closeOverlays();
  const visible = fields.filter((f) => !(f.type === "tenant" && !isPlatform()) && !(f.platform && !isPlatform()));
  const err = h("div", { class: "form-error", hidden: true });
  const submit = h("button", { class: "btn primary", type: "submit" }, submitLabel);
  const form = h("form", { novalidate: true }, intro ? h("p", { class: "muted", style: "margin:0" }, intro) : null, visible.map((f) => (f.row ? h("div", { class: "grid2" }, f.row.map((g) => field(g, values))) : field(f, values))), err);
  const flat = visible.flatMap((f) => f.row || [f]);
  const drawer = h("div", { class: "drawer", role: "dialog", "aria-modal": "true", "aria-label": title },
    h("header", {}, h("h2", {}, title), h("button", { class: "x", type: "button", "aria-label": "Close", onclick: closeOverlays }, "×")),
    form,
    h("footer", {}, h("button", { class: "btn", type: "button", onclick: closeOverlays }, "Cancel"), submit));
  submit.addEventListener("click", (e) => { e.preventDefault(); form.requestSubmit(); });
  form.addEventListener("submit", async (e) => {
    e.preventDefault();
    err.hidden = true;
    submit.disabled = true;
    try {
      await onSubmit(readForm(form, flat));
    } catch (ex) {
      err.textContent = ex.message;
      err.hidden = false;
    } finally {
      submit.disabled = false;
    }
  });
  const ov = h("div", { class: "overlay", onclick: (e) => { if (e.target === ov) closeOverlays(); } }, drawer);
  document.body.append(ov);
  const first = form.querySelector("input,select,textarea");
  if (first) first.focus();
}
function confirmDialog(title, text, okLabel, danger) {
  return new Promise((resolve) => {
    closeOverlays();
    const done = (v) => { closeOverlays(); resolve(v); };
    const dlg = h("div", { class: "dialog", role: "alertdialog", "aria-modal": "true", "aria-label": title },
      h("h2", {}, title), h("p", {}, text),
      h("div", { class: "actions", style: "justify-content:flex-end" },
        h("button", { class: "btn", onclick: () => done(false) }, "Cancel"),
        h("button", { class: `btn ${danger ? "danger" : "primary"}`, onclick: () => done(true) }, okLabel)));
    document.body.append(h("div", { class: "overlay center" }, dlg));
    dlg.querySelector(".btn:last-child").focus();
  });
}
function showSecret(title, text, secret) {
  closeOverlays();
  const copy = h("button", { class: "btn small", type: "button", onclick: async () => { try { await navigator.clipboard.writeText(secret); copy.textContent = "Copied"; } catch { copy.textContent = "Select and copy"; } } }, "Copy");
  const dlg = h("div", { class: "dialog", role: "dialog", "aria-modal": "true", "aria-label": title },
    h("h2", {}, title), h("p", {}, text), h("div", { class: "secret" }, h("span", {}, secret), copy),
    h("p", { class: "muted" }, "It is shown only now. It must be changed at the first sign-in."),
    h("div", { class: "actions", style: "justify-content:flex-end" }, h("button", { class: "btn primary", onclick: closeOverlays }, "Done")));
  document.body.append(h("div", { class: "overlay center" }, dlg));
}

/* ---------- table ---------- */
function table(columns, rows, empty) {
  const cols = columns.filter(Boolean);
  if (!rows.length) return h("div", { class: "empty" }, h("b", {}, empty[0]), empty[1] || "");
  return h("div", { class: "table-wrap" }, h("table", {},
    h("thead", {}, h("tr", {}, cols.map((c) => h("th", { class: c.cls || "", scope: "col" }, c.label)))),
    h("tbody", {}, rows.map((r) => h("tr", {}, cols.map((c) => h("td", { class: c.cls || "" }, c.render ? c.render(r) : r[c.key] ?? "—")))))));
}
const tenantCol = () => (isPlatform() && !state.scope ? { label: "Tenant", render: (r) => r.tenant_name || tenantName(r.tenant_id) } : null);
function card(title, body, action) {
  return h("section", { class: "card" }, title ? h("div", { class: "card-head" }, h("h2", {}, title), action || null) : null, body);
}
function pageHead(title, text, ...actions) {
  return h("div", { class: "page-head" }, h("div", {}, h("h1", {}, title), text ? h("p", {}, text) : null), h("div", { class: "actions" }, actions));
}
function needTenantForCreate() {
  if (isPlatform() && !state.tenants.length) { toast("Create a tenant first.", true); return true; }
  return false;
}
const defaultTenant = () => (state.scope ? Number(state.scope) : state.tenants[0] && state.tenants[0].tenant_id);

/* ---------- pages ---------- */
const PAGES = [
  { id: "overview", label: "Overview", group: "PBX" },
  { id: "extensions", label: "Extensions", group: "PBX" },
  { id: "dids", label: "Numbers (DIDs)", group: "PBX" },
  { id: "trunks", label: "SIP trunks", group: "PBX" },
  { id: "ivr", label: "IVR menus", group: "PBX" },
  { id: "voicebots", label: "Voicebots", group: "PBX" },
  { id: "voicemail", label: "Voicemail", group: "PBX" },
  { id: "live", label: "Registrations", group: "Activity" },
  { id: "calls", label: "Call records", group: "Activity" },
  { id: "webhooks", label: "CRM webhooks", group: "Activity" },
  { id: "audit", label: "Audit log", group: "Activity" },
  { id: "admins", label: "Admins", group: "Administration" },
  { id: "tenants", label: "Tenants", group: "Administration", platform: true },
  { id: "settings", label: "Platform settings", group: "Administration", platform: true },
];

const RENDER = {
  async overview() {
    const [ov, audit] = await Promise.all([api(scoped("/api/overview")), api(scoped("/api/audit?limit=8"))]);
    const kpi = (label, value) => h("div", { class: "card kpi" }, h("span", {}, label), h("b", {}, value));
    return [
      pageHead("Overview", isPlatform() && !state.scope ? "All tenants on the platform." : `Tenant ${scopeLabel()}.`),
      h("div", { class: "kpis" },
        isPlatform() && !state.scope ? kpi("Tenants", ov.tenants) : null,
        kpi("Extensions", ov.extensions), kpi("Registered now", ov.registered), kpi("Numbers (DIDs)", ov.dids),
        kpi("SIP trunks", ov.trunks), kpi("IVR menus", ov.ivr_menus), kpi("Calls today", ov.calls_today)),
      card("Recent admin activity", table([
        { label: "When", render: (r) => fmtTime(r.at) }, { label: "Who", key: "actor" }, { label: "What", key: "action" },
        { label: "Target", key: "target", cls: "wrap" }, { label: "Result", render: (r) => pill(r.result, r.result === "ok" ? "ok" : "bad") },
      ], audit, ["No activity yet"])),
    ];
  },

  async extensions() {
    const list = await api(scoped("/api/agents"));
    const create = () => {
      if (needTenantForCreate()) return;
      openForm({
        title: "New extension",
        intro: "Every mailbox gets its extension automatically when the mailbox is created. Create one here for a desk phone, or link it to a mailbox by its email.",
        fields: [
          { name: "tenant_id", label: "Tenant", type: "tenant", value: defaultTenant() },
          { row: [{ name: "extension", label: "Extension", inputmode: "numeric", placeholder: "next free", help: "Leave empty for the next free number." }, { name: "display_name", label: "Name" }] },
          { name: "email", label: "Mailbox (email)", type: "email", placeholder: "name@yourdomain", help: "The person's email on this tenant's domain. One extension per mailbox." },
          { name: "password", label: "SIP password", type: "password", help: "The phone signs in with the extension number and this password. Use 12+ characters." },
          { row: [{ name: "outbound_cli", label: "Outbound caller ID" }, { name: "call_limit", label: "Calls at once", type: "number", value: 2, min: 1 }] },
          { name: "webrtc_allowed", label: "Allow browser (WebRTC) sign-in", type: "checkbox" },
        ],
        submitLabel: "Create extension",
        onSubmit: async (v) => { const r = await api("/api/agents", { method: "POST", body: v }); closeOverlays(); toast(`Extension ${r.extension} created${r.email ? ` for ${r.email}` : ""}.`); render(); },
      });
    };
    const edit = (r) => openForm({
      title: `Extension ${r.extension}`,
      values: r,
      fields: [
        { row: [{ name: "display_name", label: "Name" }, { name: "email", label: "Mailbox (email)", type: "email", help: "Empty: not linked to a mailbox." }] },
        { name: "password", label: "New SIP password", type: "password", help: "Leave empty to keep it. A webmail user's phone stops working if you change it here." },
        { row: [{ name: "outbound_cli", label: "Outbound caller ID" }, { name: "call_limit", label: "Calls at once", type: "number", min: 1 }] },
        { row: [{ name: "cf_unconditional", label: "Forward always to" }, { name: "cf_busy", label: "Forward when busy" }] },
        { row: [{ name: "cf_no_answer", label: "Forward on no answer" }, { name: "cf_unreachable", label: "Forward when offline" }] },
        { name: "webrtc_allowed", label: "Allow browser (WebRTC) sign-in", type: "checkbox" },
        { name: "dnd", label: "Do not disturb", type: "checkbox" },
        { name: "record_calls", label: "Record calls", type: "checkbox" },
        { name: "vm_enabled", label: "Voicemail", type: "checkbox" },
        { name: "enabled", label: "Enabled", type: "checkbox" },
      ],
      onSubmit: async (v) => { await api("/api/agents", { method: "PUT", body: { ...v, extension_id: r.extension_id } }); closeOverlays(); toast("Saved."); render(); },
    });
    const del = async (r) => {
      if (!(await confirmDialog(`Delete extension ${r.extension}?`, "Phones signed in with it stop working. Calls and records stay.", "Delete", true))) return;
      await api(`/api/agents?extension_id=${r.extension_id}`, { method: "DELETE" }); toast(`Extension ${r.extension} deleted.`); render();
    };
    const fwd = (r) => [["always", r.cf_unconditional], ["busy", r.cf_busy], ["no answer", r.cf_no_answer], ["offline", r.cf_unreachable]].filter((x) => x[1]).map((x) => `${x[0]} → ${x[1]}`).join(", ");
    return [
      pageHead("Extensions", "Phones, softphones and webmail users. Status updates by itself every 10 seconds; changes reach the PBX within 10 seconds.", h("button", { class: "btn primary", onclick: create }, "New extension")),
      card(null, table([
        { label: "Extension", render: (r) => h("b", {}, r.extension) }, { label: "Name", render: (r) => r.display_name || "—" },
        { label: "Mailbox", render: (r) => r.email || h("span", { class: "muted" }, "—") }, tenantCol(),
        { label: "Status", render: (r) => (!r.enabled ? pill("Disabled", "bad") : r.online ? pill("Registered", "ok") : pill("Offline")) },
        { label: "Browser", render: (r) => (r.webrtc_allowed ? "Yes" : "No") },
        { label: "DND", render: (r) => (r.dnd ? pill("On", "warn") : "Off") },
        { label: "Forwarding", render: (r) => fwd(r) || "—", cls: "wrap" },
        { label: "", render: (r) => h("div", { class: "row-actions" }, h("button", { class: "btn small", onclick: () => edit(r) }, "Edit"), h("button", { class: "btn small danger", onclick: () => del(r) }, "Delete")) },
      ], list, ["No extensions yet", "Mailboxes get one automatically when they are created."])),
      card("Phone star-codes", h("div", { class: "note" },
        h("p", {}, "From the extension itself: *78 / *79 do not disturb on / off · *72+number / *73 forward always · *90 / *91 forward when busy · *92 / *93 forward on no answer · *70 / *71 always record on / off."),
        h("p", {}, "During a call: *1 record this call · *2 blind transfer · *3 3-way · *4+ext+# consult · *5 complete · *6 cancel."))),
    ];
  },

  async dids() {
    const list = await api(scoped("/api/dids"));
    const types = ["extension", "ivr", "queue", "voicemail", "voicebot", "application", "provider"].map((t) => [t, t]);
    const fields = (isNew) => [
      isNew ? { name: "tenant_id", label: "Tenant", type: "tenant", value: defaultTenant() } : null,
      { name: "did", label: "Number (DID)", required: true, inputmode: "tel", placeholder: "918041999001" },
      { row: [{ name: "destination_type", label: "Route to", type: "select", options: types, value: "extension" }, { name: "destination", label: "Destination", required: true, placeholder: "1001" }] },
      { row: [{ name: "match_from", label: "Only from caller (optional)" }, { name: "match_to", label: "Match To (optional)" }] },
      { name: "description", label: "Description" },
      isNew ? null : { name: "enabled", label: "Enabled", type: "checkbox" },
    ].filter(Boolean);
    const create = () => { if (needTenantForCreate()) return; openForm({ title: "New number", fields: fields(true), submitLabel: "Add number", onSubmit: async (v) => { await api("/api/dids", { method: "POST", body: v }); closeOverlays(); toast(`${v.did} added.`); render(); } }); };
    const edit = (r) => openForm({ title: `Number ${r.did}`, values: r, fields: fields(false), onSubmit: async (v) => { await api("/api/dids", { method: "PUT", body: { ...v, did_id: r.did_id, tenant_id: r.tenant_id } }); closeOverlays(); toast("Saved."); render(); } });
    const del = async (r) => { if (!(await confirmDialog(`Delete ${r.did}?`, "Calls to this number will no longer be routed.", "Delete", true))) return; await api(`/api/dids?did_id=${r.did_id}`, { method: "DELETE" }); toast(`${r.did} deleted.`); render(); };
    const upload = () => { if (needTenantForCreate()) return; openForm({
      title: "Upload numbers",
      intro: "One number per line: 918041999001,1001 (to an extension) or 918041999800,ivr,main. Existing numbers of this tenant are updated.",
      fields: [{ name: "tenant_id", label: "Tenant", type: "tenant", value: defaultTenant() }, { name: "csv", label: "Numbers", type: "textarea", rows: 10, placeholder: "918041999001,1001\n918041999800,ivr,main" }],
      submitLabel: "Upload",
      onSubmit: async (v) => { const r = await api("/api/dids/upload", { method: "POST", body: v }); closeOverlays(); toast(`${r.created} added, ${r.updated} updated${r.errors.length ? `, ${r.errors.length} skipped` : ""}.`, r.errors.length > 0); render(); },
    }); };
    return [
      pageHead("Numbers (DIDs)", "Where calls to each number go. A number belongs to one tenant.", h("button", { class: "btn", onclick: upload }, "Upload list"), h("button", { class: "btn primary", onclick: create }, "New number")),
      card(null, table([
        { label: "Number", render: (r) => h("b", {}, r.did) }, tenantCol(),
        { label: "Routes to", render: (r) => `${r.destination_type} · ${r.destination}` },
        { label: "Only from", render: (r) => r.match_from || "—" }, { label: "Description", key: "description", cls: "wrap" },
        { label: "", render: (r) => (r.enabled ? pill("Active", "ok") : pill("Disabled", "bad")) },
        { label: "", render: (r) => h("div", { class: "row-actions" }, h("button", { class: "btn small", onclick: () => edit(r) }, "Edit"), h("button", { class: "btn small danger", onclick: () => del(r) }, "Delete")) },
      ], list, ["No numbers yet", "Add the numbers your SIP provider gives you."])),
    ];
  },

  async trunks() {
    const list = await api(scoped("/api/trunks"));
    const profiles = ["generic", "airtel", "tata", "reliance", "vodafone", "bsnl"].map((p) => [p, p]);
    const fields = (isNew) => [
      isNew ? { name: "tenant_id", label: "Tenant", type: "tenant", value: defaultTenant() } : null,
      { row: [{ name: "name", label: "Name", required: true }, { name: "profile", label: "Provider profile", type: "select", options: profiles, value: "generic" }] },
      { row: [{ name: "sip_proxy_host", label: "Provider SIP host", required: true }, { name: "sip_proxy_port", label: "Port", type: "number", value: 5060 }] },
      { name: "register_required", label: "Register with the provider", type: "checkbox", value: true },
      { row: [{ name: "auth_username", label: "Username" }, { name: "auth_password", label: isNew ? "Password" : "New password", type: "password", help: isNew ? null : "Leave empty to keep it." }] },
      { row: [{ name: "codec_prefs", label: "Codecs", value: "PCMA,PCMU,G722" }, { name: "pivot_number", label: "Pivot number" }] },
      { name: "register_dids", label: "Number prefixes sent out this trunk", help: "Outgoing calls to these prefixes use this trunk; otherwise the first trunk." },
      isNew ? null : { name: "enabled", label: "Enabled", type: "checkbox" },
    ].filter(Boolean);
    const create = () => { if (needTenantForCreate()) return; openForm({ title: "New SIP trunk", fields: fields(true), submitLabel: "Add trunk", onSubmit: async (v) => { await api("/api/trunks", { method: "POST", body: v }); closeOverlays(); toast(`${v.name} added. A trunk that registers is picked up when the PBX restarts.`); render(); } }); };
    const edit = (r) => openForm({ title: r.name, values: r, fields: fields(false), onSubmit: async (v) => { await api("/api/trunks", { method: "PUT", body: { ...v, trunk_id: r.trunk_id, tenant_id: r.tenant_id } }); closeOverlays(); toast("Saved."); render(); } });
    const del = async (r) => { if (!(await confirmDialog(`Delete trunk ${r.name}?`, "Calls through this provider stop.", "Delete", true))) return; await api(`/api/trunks?trunk_id=${r.trunk_id}`, { method: "DELETE" }); toast(`${r.name} deleted.`); render(); };
    return [
      pageHead("SIP trunks", "Connections to telephone providers for calls in and out of the PSTN (up to 5 per tenant).", h("button", { class: "btn primary", onclick: create }, "New trunk")),
      card(null, table([
        { label: "Name", render: (r) => h("b", {}, r.name) }, tenantCol(), { label: "Provider", render: (r) => `${r.sip_proxy_host}:${r.sip_proxy_port}` },
        { label: "Profile", key: "profile" }, { label: "Registers", render: (r) => (r.register_required ? "Yes" : "No") },
        { label: "Username", render: (r) => r.auth_username || "—" }, { label: "Password", render: (r) => (r.has_secret ? "Set" : "—") },
        { label: "", render: (r) => (r.enabled ? pill("Active", "ok") : pill("Disabled", "bad")) },
        { label: "", render: (r) => h("div", { class: "row-actions" }, h("button", { class: "btn small", onclick: () => edit(r) }, "Edit"), h("button", { class: "btn small danger", onclick: () => del(r) }, "Delete")) },
      ], list, ["No SIP trunks", "Calls between extensions work without one."])),
    ];
  },

  async ivr() {
    const flat = await api(scoped("/api/ivr"));
    const menus = [];
    for (const r of flat) {
      let m = menus.find((x) => x.menu_id === r.menu_id);
      if (!m) { m = { ...r, options: [] }; menus.push(m); }
      if (r.digit) m.options.push(`${r.digit} → ${r.dest_type} ${r.destination}`);
    }
    const create = () => { if (needTenantForCreate()) return; openForm({
      title: "New IVR menu",
      fields: [
        { name: "tenant_id", label: "Tenant", type: "tenant", value: defaultTenant() },
        { name: "name", label: "Name", required: true, placeholder: "main" },
        { name: "prompt_text", label: "Greeting text", type: "textarea", rows: 3, help: "Spoken by the text-to-speech worker." },
        { row: [{ name: "timeout_seconds", label: "Wait (seconds)", type: "number", value: 12 }, { name: "timeout_dest", label: "Then go to (extension)" }] },
        { name: "options_text", label: "Keys", type: "textarea", rows: 4, placeholder: "1,extension,1001\n2,extension,1002\n3,voicemail,1003", help: "One per line: key,type,destination" },
      ],
      submitLabel: "Create menu",
      onSubmit: async (v) => {
        const options = (v.options_text || "").split("\n").map((l) => l.split(",").map((x) => x.trim())).filter((p) => p[0] && p[1]).map((p) => (p.length === 2 ? { digit: p[0], dest_type: "extension", dest: p[1] } : { digit: p[0], dest_type: p[1], dest: p[2] }));
        await api("/api/ivr", { method: "POST", body: { tenant_id: v.tenant_id, name: v.name, prompt_text: v.prompt_text, timeout_seconds: v.timeout_seconds || 12, timeout_dest_type: "extension", timeout_dest: v.timeout_dest, options } });
        closeOverlays(); toast(`Menu ${v.name} created.`); render();
      },
    }); };
    return [
      pageHead("IVR menus", "Auto-attendant: callers press a key to reach a person, a queue or voicemail.", h("button", { class: "btn primary", onclick: create }, "New menu")),
      card(null, table([
        { label: "Menu", render: (r) => h("b", {}, r.name) }, tenantCol(), { label: "Keys", render: (r) => r.options.join(" · ") || "—", cls: "wrap" },
        { label: "No key", render: (r) => (r.timeout_dest ? `${r.timeout_seconds}s → ${r.timeout_dest_type} ${r.timeout_dest}` : "—") },
        { label: "Greeting", render: (r) => (r.prompt_path ? pill("Ready", "ok") : r.prompt_text ? pill("Waiting for TTS", "warn") : "—") },
      ], menus, ["No IVR menus"])),
    ];
  },

  async voicebots() {
    const list = await api(scoped("/api/voicebots"));
    const create = () => { if (needTenantForCreate()) return; openForm({
      title: "New voicebot",
      fields: [
        { name: "tenant_id", label: "Tenant", type: "tenant", value: defaultTenant() },
        { name: "name", label: "Name", required: true },
        { row: [{ name: "match_from", label: "Calls from (optional)" }, { name: "match_to", label: "Calls to (optional)" }] },
        { name: "stt_url", label: "Speech-to-text URL", platform: true, help: "Platform default when empty." },
        { name: "tts_url", label: "Text-to-speech URL", platform: true },
      ],
      submitLabel: "Create voicebot",
      onSubmit: async (v) => { await api("/api/voicebots", { method: "POST", body: v }); closeOverlays(); toast(`${v.name} created.`); render(); },
    }); };
    return [
      pageHead("Voicebots", "AI agents that answer calls, matched by the caller or the number dialled.", h("button", { class: "btn primary", onclick: create }, "New voicebot")),
      card(null, table([
        { label: "Name", render: (r) => h("b", {}, r.name) }, tenantCol(), { label: "From", render: (r) => r.match_from || "any" }, { label: "To", render: (r) => r.match_to || "any" },
        { label: "Speech services", render: (r) => (r.stt_url || r.tts_url ? "Custom" : "Platform default") },
        { label: "", render: (r) => (r.enabled === false ? pill("Disabled", "bad") : pill("Active", "ok")) },
      ], list, ["No voicebots"])),
    ];
  },

  async voicemail() {
    const [boxes, msgs] = await Promise.all([api(scoped("/api/mailboxes")), api(scoped("/api/voicemail"))]);
    const edit = (r) => openForm({
      title: `Mailbox ${r.mailbox}`, values: r,
      fields: [{ name: "email", label: "Send new messages to", type: "email" }, { name: "pin", label: "New PIN", type: "password", inputmode: "numeric", help: "4-10 digits. Leave empty to keep it." }],
      onSubmit: async (v) => { await api("/api/mailboxes", { method: "PUT", body: { ...v, box_id: r.box_id } }); closeOverlays(); toast("Saved."); render(); },
    });
    return [
      pageHead("Voicemail", "Dial *97 or 5000 to listen; messages can also be emailed with a transcript."),
      card("Mailboxes", table([
        { label: "Mailbox", render: (r) => h("b", {}, r.mailbox) }, tenantCol(), { label: "Email", render: (r) => r.email || "—" }, { label: "PIN", render: (r) => (r.has_pin ? "Set" : pill("Not set", "warn")) },
        { label: "", render: (r) => h("div", { class: "row-actions" }, h("button", { class: "btn small", onclick: () => edit(r) }, "Edit")) },
      ], boxes, ["No mailboxes"])),
      card("Messages", table([
        { label: "Received", render: (r) => fmtTime(r.created_at) }, { label: "Mailbox", key: "mailbox" }, { label: "From", key: "caller" },
        { label: "Length", render: (r) => `${r.duration_sec || 0}s`, cls: "num" }, { label: "Summary", render: (r) => r.summary || r.transcript || "—", cls: "wrap" },
        { label: "Emailed", render: (r) => (r.email_sent ? "Yes" : "No") },
      ], msgs, ["No messages"])),
    ];
  },

  async live() {
    const [binds, queues] = await Promise.all([api(scoped("/api/bindings")), api(scoped("/api/queues"))]);
    const qs = [];
    for (const r of queues) { let q = qs.find((x) => x.queue_id === r.queue_id); if (!q) { q = { ...r, members: [] }; qs.push(q); } if (r.extension) q.members.push(r.extension); }
    return [
      pageHead("Registrations", "Phones and browsers signed in right now.", h("button", { class: "btn", onclick: render }, "Refresh")),
      card("Signed-in devices", table([
        { label: "Extension", render: (r) => h("b", {}, r.aor) }, { label: "Transport", render: (r) => (/WS/.test(r.transport) ? `${r.transport} (browser)` : r.transport) },
        { label: "From", render: (r) => `${r.source_ip}:${r.source_port}` }, { label: "Device", key: "user_agent", cls: "wrap" }, { label: "Until", render: (r) => fmtTime(r.expires_at) },
      ], binds, ["Nobody is signed in"])),
      card("Queues", table([
        { label: "Queue", render: (r) => h("b", {}, r.name) }, { label: "Members", render: (r) => r.members.join(", ") || "—" },
        { label: "Ring each", render: (r) => `${r.ring_seconds}s` }, { label: "Give up after", render: (r) => `${r.timeout_seconds}s` },
      ], qs, ["No queues"])),
    ];
  },

  async calls() {
    const [cdr, recs] = await Promise.all([api(scoped("/api/cdr?limit=100")), api(scoped("/api/recordings"))]);
    return [
      pageHead("Call records", "The latest 100 calls and recordings."),
      card("Calls", table([
        { label: "Started", render: (r) => fmtTime(r.started_at) }, { label: "From", key: "caller" }, { label: "To", key: "callee" },
        { label: "Length", render: (r) => (r.duration_sec != null ? `${r.duration_sec}s` : "—"), cls: "num" },
        { label: "Result", render: (r) => (r.disposition ? pill(r.disposition, /answer/i.test(r.disposition) ? "ok" : "") : "—") },
      ], cdr, ["No calls yet"])),
      card("Recordings", table([
        { label: "When", render: (r) => fmtTime(r.created_at) }, { label: "From", key: "caller" }, { label: "To", key: "callee" },
        { label: "Length", render: (r) => `${r.duration_sec || 0}s`, cls: "num" }, { label: "File", key: "audio_path", cls: "wrap" },
      ], recs, ["No recordings"])),
    ];
  },

  async webhooks() {
    const list = await api(scoped("/api/webhooks"));
    return [
      pageHead("CRM webhooks", "Call events sent to the CRM (call.start, call.end, recording.ready), signed with HMAC."),
      card(null, table([
        { label: "When", render: (r) => fmtTime(r.created_at) }, { label: "Event", key: "event_type" }, { label: "From", render: (r) => r.caller || "—" }, { label: "To", render: (r) => r.callee || "—" },
        { label: "Delivered", render: (r) => (r.delivered ? pill("Delivered", "ok") : r.attempts ? pill(`Retrying (${r.attempts})`, "warn") : pill("Queued")) },
        { label: "Last error", render: (r) => r.last_error || "—", cls: "wrap" },
      ], list, ["No events yet"])),
    ];
  },

  async audit() {
    const list = await api(scoped("/api/audit?limit=200"));
    return [
      pageHead("Audit log", "Every sign-in and change, newest first."),
      card(null, table([
        { label: "When", render: (r) => fmtTime(r.at) }, { label: "Who", key: "actor" }, { label: "Role", render: (r) => r.role.replace("_", " ") },
        isPlatform() && !state.scope ? { label: "Tenant", render: (r) => (r.tenant_id ? tenantName(r.tenant_id) : "Platform") } : null,
        { label: "Action", key: "action" }, { label: "Target", key: "target", cls: "wrap" },
        { label: "Result", render: (r) => pill(r.result, r.result === "ok" ? "ok" : "bad") }, { label: "Address", key: "ip" },
      ], list, ["Nothing yet"])),
    ];
  },

  async admins() {
    const list = await api(scoped("/api/users"));
    const create = () => {
      const roles = isPlatform() ? [["tenant_admin", "Tenant admin"], ["super_admin", "Platform admin (all tenants)"]] : [["tenant_admin", "Tenant admin"]];
      openForm({
        title: "New admin",
        intro: "They get a temporary password to change at their first sign-in.",
        fields: [
          { row: [{ name: "email", label: "Email", type: "email", required: true }, { name: "name", label: "Name" }] },
          isPlatform() ? { name: "role", label: "Role", type: "select", options: roles, value: "tenant_admin" } : null,
          { name: "tenant_id", label: "Tenant", type: "tenant", value: defaultTenant(), help: "Ignored for platform admins." },
        ].filter(Boolean),
        submitLabel: "Create admin",
        onSubmit: async (v) => {
          const body = { ...v, role: v.role || "tenant_admin" };
          if (body.role === "super_admin") body.tenant_id = null;
          const r = await api("/api/users", { method: "POST", body });
          showSecret("Admin created", `Give ${r.email} this temporary password:`, r.temporary_password);
          render();
        },
      });
    };
    const reset = async (r) => {
      if (!(await confirmDialog(`Reset the password of ${r.email}?`, "They are signed out everywhere and get a temporary password.", "Reset password"))) return;
      const out = await api("/api/users/reset", { method: "POST", body: { user_id: r.user_id } });
      showSecret("Password reset", `Give ${out.email} this temporary password:`, out.temporary_password);
      render();
    };
    const resetMfa = async (r) => {
      if (!(await confirmDialog(`Reset two-step sign-in for ${r.email}?`, "For a lost phone. They are signed out; platform admins set it up again at their next sign-in.", "Reset two-step"))) return;
      await api("/api/users/reset-mfa", { method: "POST", body: { user_id: r.user_id } }); toast(`Two-step sign-in reset for ${r.email}.`); render();
    };
    const toggle = async (r) => { await api("/api/users", { method: "PUT", body: { user_id: r.user_id, enabled: !r.enabled } }); toast(r.enabled ? `${r.email} disabled.` : `${r.email} enabled.`); render(); };
    const del = async (r) => { if (!(await confirmDialog(`Delete ${r.email}?`, "They can no longer sign in.", "Delete", true))) return; await api(`/api/users?user_id=${r.user_id}`, { method: "DELETE" }); toast(`${r.email} deleted.`); render(); };
    const self = (r) => r.email === state.me.email;
    return [
      pageHead("Admins", isPlatform() ? "Platform admins manage every tenant; tenant admins only their own." : "People who can manage this tenant.", h("button", { class: "btn primary", onclick: create }, "New admin")),
      card(null, table([
        { label: "Admin", render: (r) => h("div", {}, h("b", {}, r.name || r.email), h("div", { class: "muted" }, r.email)) },
        { label: "Role", render: (r) => (r.role === "super_admin" ? h("span", { class: "badge" }, "Platform") : "Tenant admin") },
        isPlatform() && !state.scope ? { label: "Tenant", render: (r) => r.tenant_name || "All" } : null,
        { label: "Status", render: (r) => (!r.enabled ? pill("Disabled", "bad") : r.locked ? pill("Locked", "bad") : r.must_change_password ? pill("Invited", "warn") : pill("Active", "ok")) },
        { label: "Two-step", render: (r) => (r.mfa_enabled ? pill("On", "ok") : r.role === "super_admin" ? pill("Not set up", "warn") : "Off") },
        { label: "Last sign-in", render: (r) => fmtTime(r.last_login_at) },
        { label: "", render: (r) => (self(r) ? h("span", { class: "muted" }, "You") : h("div", { class: "row-actions" },
          h("button", { class: "btn small", onclick: () => reset(r) }, "Reset password"),
          isPlatform() && r.mfa_enabled ? h("button", { class: "btn small", onclick: () => resetMfa(r) }, "Reset two-step") : null,
          h("button", { class: "btn small", onclick: () => toggle(r) }, r.enabled ? "Disable" : "Enable"),
          h("button", { class: "btn small danger", onclick: () => del(r) }, "Delete"))) },
      ], list, ["No admins"])),
    ];
  },

  async tenants() {
    const list = await api("/api/tenants");
    const create = () => openForm({
      title: "New tenant",
      intro: "A tenant is one customer with its own SIP domain. Its users' extensions live on that domain.",
      fields: [
        { row: [{ name: "tenant_name", label: "Name", required: true }, { name: "sip_domain", label: "SIP domain", required: true, placeholder: "example.com" }] },
        { row: [{ name: "max_agents", label: "Extension limit", type: "number", value: 50, min: 1 }, { name: "max_trunks", label: "Trunk limit (max 5)", type: "number", value: 5, min: 1 }] },
      ],
      submitLabel: "Create tenant",
      onSubmit: async (v) => { await api("/api/tenants", { method: "POST", body: v }); closeOverlays(); toast(`${v.tenant_name} created. Add a tenant admin under Admins.`); await loadTenants(); render(); },
    });
    const edit = (r) => openForm({
      title: r.tenant_name, values: r,
      fields: [
        { name: "tenant_name", label: "Name" },
        { row: [{ name: "max_agents", label: "Extension limit", type: "number", min: 1 }, { name: "max_trunks", label: "Trunk limit (max 5)", type: "number", min: 1 }] },
        { name: "enabled", label: "Enabled (a disabled tenant's admins cannot sign in)", type: "checkbox" },
      ],
      onSubmit: async (v) => { await api("/api/tenants", { method: "PUT", body: { ...v, tenant_id: r.tenant_id } }); closeOverlays(); toast("Saved."); await loadTenants(); render(); },
    });
    return [
      pageHead("Tenants", "Customers on the platform.", h("button", { class: "btn primary", onclick: create }, "New tenant")),
      card(null, table([
        { label: "Tenant", render: (r) => h("b", {}, r.tenant_name) }, { label: "SIP domain", key: "sip_domain" },
        { label: "Extensions", render: (r) => `${r.extensions} / ${r.max_agents}`, cls: "num" }, { label: "Numbers", key: "dids", cls: "num" },
        { label: "Trunks", render: (r) => `${r.trunks} / ${r.max_trunks}`, cls: "num" },
        { label: "", render: (r) => (r.enabled ? pill("Active", "ok") : pill("Disabled", "bad")) },
        { label: "", render: (r) => h("div", { class: "row-actions" }, h("button", { class: "btn small", onclick: () => { state.scope = String(r.tenant_id); go("overview"); } }, "Open"), h("button", { class: "btn small", onclick: () => edit(r) }, "Edit")) },
      ], list, ["No tenants yet"])),
    ];
  },

  async settings() {
    const s = await api("/api/settings");
    const fields = [
      { name: "sip_log_enabled", label: "SIP log", type: "checkbox" }, { name: "sip_debug", label: "SIP debug (verbose)", type: "checkbox" },
      { name: "rtp_record_dir", label: "Recordings folder" },
      { row: [{ name: "smtp_host", label: "SMTP host" }, { name: "smtp_port", label: "SMTP port", type: "number" }] },
      { row: [{ name: "smtp_user", label: "SMTP user" }, { name: "smtp_pass", label: "SMTP password", type: "password", help: "Leave empty to keep it." }] },
      { name: "smtp_from", label: "Voicemail email sender" }, { name: "smtp_tls", label: "SMTP STARTTLS", type: "checkbox" },
      { row: [{ name: "stt_url", label: "Speech-to-text URL" }, { name: "tts_url", label: "Text-to-speech URL" }] },
      { row: [{ name: "tts_voice", label: "Voice" }, { name: "llm_model", label: "LLM model" }] },
      { name: "llm_url", label: "LLM URL" },
      { row: [{ name: "webhook_url", label: "CRM webhook URL" }, { name: "webhook_secret", label: "Webhook secret", type: "password", help: s.webhook_secret_set ? "Set. Leave empty to keep it." : "Not set." }] },
    ];
    const edit = () => openForm({ title: "Platform settings", values: s, fields, onSubmit: async (v) => { await api("/api/settings", { method: "PUT", body: v }); closeOverlays(); toast("Saved."); render(); } });
    const show = (label, value) => h("tr", {}, h("th", { scope: "row" }, label), h("td", { class: "wrap" }, value === null || value === undefined || value === "" ? "—" : String(value)));
    return [
      pageHead("Platform settings", "Shared by every tenant: logging, voicemail email, speech services and the CRM webhook.", h("button", { class: "btn primary", onclick: edit }, "Edit")),
      card(null, h("div", { class: "table-wrap" }, h("table", {}, h("tbody", {},
        show("SIP log", s.sip_log_enabled ? "On" : "Off"), show("SIP debug", s.sip_debug ? "On" : "Off"), show("Recordings folder", s.rtp_record_dir),
        show("SMTP", s.smtp_host ? `${s.smtp_host}:${s.smtp_port || ""} as ${s.smtp_user || "—"}` : ""), show("Voicemail sender", s.smtp_from),
        show("Speech-to-text", s.stt_url), show("Text-to-speech", s.tts_url ? `${s.tts_url} (${s.tts_voice || "default voice"})` : ""),
        show("LLM", s.llm_url ? `${s.llm_url} · ${s.llm_model || ""}` : ""), show("CRM webhook", s.webhook_url ? `${s.webhook_url}${s.webhook_secret_set ? " (signed)" : ""}` : ""))))),
    ];
  },
};

function scopeLabel() {
  if (!isPlatform()) return state.me.tenant ? state.me.tenant.tenant_name : "";
  return state.scope ? tenantName(Number(state.scope)) : "All tenants";
}

/* ---------- shell ---------- */
async function loadTenants() { state.tenants = await api("/api/tenants"); }
function go(page) {
  state.page = page;
  state.navOpen = false;
  if (location.hash !== `#${page}`) history.pushState(null, "", `#${page}`);
  render();
}
// back / forward and links typed into the address bar
window.addEventListener("popstate", () => { const p = location.hash.slice(1) || "overview"; if (p !== state.page) { state.page = p; render(); } });
window.addEventListener("hashchange", () => { const p = location.hash.slice(1) || "overview"; if (p !== state.page) { state.page = p; render(); } });

function nav() {
  const groups = [];
  for (const p of PAGES) {
    if (p.platform && !isPlatform()) continue;
    let g = groups.find((x) => x.name === p.group);
    if (!g) { g = { name: p.group, items: [] }; groups.push(g); }
    g.items.push(p);
  }
  return h("nav", { class: "nav", "aria-label": "Sections" },
    h("div", { class: "brand" }, h("span", { class: "brand-mark" }, "N"), "NadhiVox PBX"),
    groups.map((g) => [h("h6", {}, g.name), g.items.map((p) => h("button", { class: state.page === p.id ? "active" : "", "aria-current": state.page === p.id ? "page" : null, onclick: () => go(p.id) }, icon(p.id), p.label))]));
}
function userMenu() {
  const pop = h("div", { class: "menu-pop", hidden: true },
    h("button", { onclick: () => { pop.hidden = true; changePasswordForm(); } }, "Change password"),
    h("button", { onclick: () => { pop.hidden = true; twoStepDialog(); } }, state.me.mfa_enabled ? "Two-step sign-in: on" : "Turn on two-step sign-in"),
    h("button", { onclick: async () => { await api("/api/auth/logout", { method: "POST", body: {} }).catch(() => null); state.me = null; renderLogin(); } }, "Sign out"));
  const btn = h("button", { class: "icon-btn", "aria-label": "Account", "aria-haspopup": "menu", onclick: (e) => { e.stopPropagation(); pop.hidden = !pop.hidden; } }, h("span", { class: "avatar" }, initials(state.me.name || state.me.email)));
  return h("div", { class: "menu" }, btn, pop);
}
function topbar() {
  let scope;
  if (isPlatform()) {
    const sel = h("select", { "aria-label": "Tenant", onchange: (e) => { state.scope = e.target.value; render(); } },
      h("option", { value: "" }, "All tenants"),
      state.tenants.map((t) => h("option", { value: t.tenant_id, selected: String(t.tenant_id) === state.scope ? "selected" : null }, `${t.tenant_name} · ${t.sip_domain}`)));
    scope = h("div", { class: "scope" }, sel);
  } else {
    scope = h("div", { class: "scope" }, h("span", { class: "badge" }, state.me.tenant ? `${state.me.tenant.tenant_name} · ${state.me.tenant.sip_domain}` : ""));
  }
  return h("header", { class: "topbar" },
    h("button", { class: "icon-btn menu-btn", "aria-label": "Open menu", onclick: () => { state.navOpen = !state.navOpen; document.querySelector(".shell").classList.toggle("nav-open", state.navOpen); } }, icon("menu")),
    scope,
    h("div", { class: "who" }, h("div", { class: "who-copy" }, h("b", {}, state.me.name || state.me.email), h("small", {}, state.me.role === "super_admin" ? "Platform owner" : "Tenant admin")), userMenu()));
}

let renderSeq = 0;
async function render() {
  if (!state.me) return renderLogin();
  if (state.me.must_change_password) return renderForcedChange();
  const page = PAGES.find((p) => p.id === state.page && !(p.platform && !isPlatform())) ? state.page : "overview";
  state.page = page;
  const content = h("main", { class: "content", id: "content" }, h("div", { class: "muted" }, "Loading…"));
  root.replaceChildren(h("div", { class: `shell ${state.navOpen ? "nav-open" : ""}` }, nav(), h("div", { class: "main" }, topbar(), content)));
  const seq = ++renderSeq;
  try {
    const parts = await RENDER[page]();
    if (seq === renderSeq) content.replaceChildren(...parts.flat().filter(Boolean));
  } catch (e) {
    if (seq === renderSeq && state.me) content.replaceChildren(h("div", { class: "card" }, h("div", { class: "empty" }, h("b", {}, "This page could not load"), e.message)));
  }
}

// pages with live state refresh themselves (registrations change when people sign in or close webmail); never while a
// form / dialog is open or the tab is hidden
const LIVE_PAGES = new Set(["overview", "extensions", "live"]);
async function refreshContent() {
  if (!state.me || document.hidden || document.querySelector(".overlay") || !LIVE_PAGES.has(state.page)) return;
  const content = document.getElementById("content");
  if (!content) return;
  const seq = renderSeq, page = state.page;
  try {
    const parts = await RENDER[page]();
    if (seq === renderSeq && state.page === page && !document.querySelector(".overlay")) content.replaceChildren(...parts.flat().filter(Boolean));
  } catch { /* keep what is shown; the next tick tries again */ }
}
setInterval(refreshContent, 10000);
document.addEventListener("visibilitychange", () => { if (!document.hidden) refreshContent(); });

/* ---------- sign-in ---------- */
function gate(...children) { root.replaceChildren(h("div", { class: "gate" }, h("div", { class: "gate-card" }, h("div", { class: "brand" }, h("span", { class: "brand-mark" }, "N"), "NadhiVox PBX"), children))); }
function renderLogin(notice) {
  closeOverlays();
  const err = h("div", { class: "form-error", hidden: !notice }, notice || "");
  const btn = h("button", { class: "btn primary block", type: "submit" }, "Sign in");
  const form = h("form", { class: "field", style: "gap:14px" },
    h("label", { class: "field" }, h("span", {}, "Email"), h("input", { type: "email", name: "email", autocomplete: "username", required: true })),
    h("label", { class: "field" }, h("span", {}, "Password"), h("input", { type: "password", name: "password", autocomplete: "current-password", required: true })),
    err, btn);
  form.addEventListener("submit", async (e) => {
    e.preventDefault();
    btn.disabled = true; err.hidden = true;
    try {
      const r = await api("/api/auth/login", { method: "POST", body: { email: form.elements.email.value, password: form.elements.password.value }, quiet401: true });
      await signedIn(r.user);
    } catch (ex) { err.textContent = ex.message; err.hidden = false; err.classList.remove("info"); }
    finally { btn.disabled = false; }
  });
  gate(h("h1", {}, "Sign in"), h("p", {}, "Platform owners manage every tenant; tenant admins manage their own."), form);
  form.elements.email.focus();
}
function passwordFields(form) {
  return [
    h("label", { class: "field" }, h("span", {}, "Current password"), h("input", { type: "password", name: "current", autocomplete: "current-password", required: true })),
    h("label", { class: "field" }, h("span", {}, "New password"), h("input", { type: "password", name: "new", autocomplete: "new-password", required: true }), h("small", {}, "12+ characters with upper- and lower-case letters and a digit.")),
    h("label", { class: "field" }, h("span", {}, "New password again"), h("input", { type: "password", name: "again", autocomplete: "new-password", required: true })),
  ];
}
async function submitPassword(form, err) {
  if (form.elements.new.value !== form.elements.again.value) throw new Error("The new passwords do not match.");
  await api("/api/auth/password", { method: "POST", body: { current: form.elements.current.value, new: form.elements.new.value } });
}
function renderForcedChange() {
  const err = h("div", { class: "form-error", hidden: true });
  const btn = h("button", { class: "btn primary block", type: "submit" }, "Save and continue");
  const form = h("form", { class: "field", style: "gap:14px" }, passwordFields(), err, btn);
  form.addEventListener("submit", async (e) => {
    e.preventDefault(); btn.disabled = true; err.hidden = true;
    try { await submitPassword(form, err); const r = await api("/api/auth/me"); await signedIn(r.user); toast("Password changed."); }
    catch (ex) { err.textContent = ex.message; err.hidden = false; }
    finally { btn.disabled = false; }
  });
  gate(h("h1", {}, "Choose your password"), h("p", {}, `Signed in as ${state.me.email} with a temporary password. Choose your own to continue.`), form);
}
function changePasswordForm() {
  closeOverlays();
  const err = h("div", { class: "form-error", hidden: true });
  const form = h("form", { class: "field", style: "gap:14px" }, passwordFields(), err);
  const dlg = h("div", { class: "dialog", role: "dialog", "aria-modal": "true", "aria-label": "Change password" }, h("h2", {}, "Change password"), form,
    h("div", { class: "actions", style: "justify-content:flex-end" }, h("button", { class: "btn", type: "button", onclick: closeOverlays }, "Cancel"), h("button", { class: "btn primary", type: "button", onclick: () => form.requestSubmit() }, "Change password")));
  form.addEventListener("submit", async (e) => {
    e.preventDefault(); err.hidden = true;
    try { await submitPassword(form, err); closeOverlays(); toast("Password changed. Other sessions were signed out."); }
    catch (ex) { err.textContent = ex.message; err.hidden = false; }
  });
  document.body.append(h("div", { class: "overlay center" }, dlg));
  form.elements.current.focus();
}
async function signedIn(user) {
  state.me = user;
  if (user.mfa_pending) return renderMfaCode();
  if (user.must_change_password) return renderForcedChange();
  if (user.mfa_setup_required) return renderMfaSetup(true);
  if (user.role !== "tenant_admin") await loadTenants(); else state.tenants = user.tenant ? [user.tenant] : [];
  state.page = location.hash.slice(1) || "overview";
  render();
}

/* ---------- two-step sign-in ---------- */
function codeInput(name) {
  return h("input", { type: "text", name, inputmode: "numeric", autocomplete: "one-time-code", maxlength: 12, required: true, placeholder: "123456", style: "font-size:22px;letter-spacing:0.25em;text-align:center" });
}
function renderMfaCode() {
  const err = h("div", { class: "form-error", hidden: true });
  const btn = h("button", { class: "btn primary block", type: "submit" }, "Verify");
  const form = h("form", { class: "field", style: "gap:14px" }, h("label", { class: "field" }, h("span", {}, "Code from your authenticator app"), codeInput("code"), h("small", {}, "Lost your phone? Enter one of your recovery codes instead.")), err, btn);
  form.addEventListener("submit", async (e) => {
    e.preventDefault(); btn.disabled = true; err.hidden = true;
    try { const r = await api("/api/auth/mfa/verify", { method: "POST", body: { code: form.elements.code.value } }); await signedIn(r.user); }
    catch (ex) { if (ex.status === 401) { state.me = null; renderLogin(ex.message); return; } err.textContent = ex.message; err.hidden = false; form.elements.code.select(); }
    finally { btn.disabled = false; }
  });
  gate(h("h1", {}, "Two-step sign-in"), h("p", {}, `Signed in as ${state.me.email}. Enter the 6-digit code.`), form,
    h("button", { class: "link", type: "button", onclick: async () => { await api("/api/auth/logout", { method: "POST", body: {} }).catch(() => null); state.me = null; renderLogin(); } }, "Use another account"));
  form.elements.code.focus();
}
function recoveryView(codes, onDone) {
  const text = codes.join("\n");
  const copy = h("button", { class: "btn small", type: "button", onclick: async () => { try { await navigator.clipboard.writeText(text); copy.textContent = "Copied"; } catch { copy.textContent = "Select and copy"; } } }, "Copy all");
  return [
    h("h1", {}, "Save your recovery codes"),
    h("p", {}, "Each code signs you in once if you lose your phone. Keep them somewhere safe - they are shown only now."),
    h("div", { class: "secret", style: "display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:6px 16px;font-size:15px" }, codes.map((c) => h("span", {}, c))),
    h("div", { class: "actions" }, copy),
    h("button", { class: "btn primary block", type: "button", onclick: onDone }, "I have saved them"),
  ];
}
async function mfaSetupBody(onEnabled) {
  const s = await api("/api/auth/mfa/setup", { method: "POST", body: {} });
  const err = h("div", { class: "form-error", hidden: true });
  const btn = h("button", { class: "btn primary block", type: "submit" }, "Turn on");
  const form = h("form", { class: "field", style: "gap:14px" }, h("label", { class: "field" }, h("span", {}, "Code shown in the app"), codeInput("code")), err, btn);
  form.addEventListener("submit", async (e) => {
    e.preventDefault(); btn.disabled = true; err.hidden = true;
    try { const r = await api("/api/auth/mfa/enable", { method: "POST", body: { code: form.elements.code.value } }); onEnabled(r.recovery_codes); }
    catch (ex) { err.textContent = ex.message; err.hidden = false; }
    finally { btn.disabled = false; }
  });
  return [
    h("p", {}, "1. Scan this with an authenticator app (Google Authenticator, Microsoft Authenticator, 1Password, Authy…)."),
    h("img", { src: s.qr, alt: "QR code for your authenticator app", width: 200, height: 200, style: "display:block;margin:0 auto;border-radius:8px;background:#fff" }),
    h("p", { class: "muted", style: "font-size:13px" }, "Can't scan? Enter this key: ", h("code", {}, s.secret)),
    h("p", {}, "2. Enter the 6-digit code it shows."),
    form,
  ];
}
async function renderMfaSetup(required) {
  gate(h("p", { class: "muted" }, "Loading…"));
  try {
    const body = await mfaSetupBody((codes) => gate(...recoveryView(codes, async () => { const r = await api("/api/auth/me"); await signedIn(r.user); })));
    gate(h("h1", {}, "Set up two-step sign-in"), h("p", {}, required ? "Platform admins need a code from their phone at every sign-in." : "A code from your phone at every sign-in."), ...body,
      h("button", { class: "link", type: "button", onclick: async () => { await api("/api/auth/logout", { method: "POST", body: {} }).catch(() => null); state.me = null; renderLogin(); } }, "Sign out"));
    root.querySelector("input[name=code]").focus();
  } catch (ex) { gate(h("h1", {}, "Two-step sign-in"), h("div", { class: "form-error" }, ex.message)); }
}
async function twoStepDialog() {
  closeOverlays();
  const dlg = h("div", { class: "dialog", role: "dialog", "aria-modal": "true", "aria-label": "Two-step sign-in" });
  document.body.append(h("div", { class: "overlay center" }, dlg));
  const close = h("button", { class: "btn", type: "button", onclick: closeOverlays }, "Close");
  if (state.me.mfa_enabled) {
    if (state.me.role === "super_admin") {
      dlg.append(h("h2", {}, "Two-step sign-in is on"), h("p", {}, "Platform admins must keep it on. If you lose your phone, sign in with a recovery code, or ask another platform admin to reset it."), h("div", { class: "actions", style: "justify-content:flex-end" }, close));
      return;
    }
    const err = h("div", { class: "form-error", hidden: true });
    const form = h("form", { class: "field", style: "gap:14px" }, h("label", { class: "field" }, h("span", {}, "Your password"), h("input", { type: "password", name: "password", autocomplete: "current-password", required: true })), err);
    form.addEventListener("submit", async (e) => {
      e.preventDefault(); err.hidden = true;
      try { await api("/api/auth/mfa/disable", { method: "POST", body: { password: form.elements.password.value } }); state.me.mfa_enabled = false; closeOverlays(); toast("Two-step sign-in is off."); render(); }
      catch (ex) { err.textContent = ex.message; err.hidden = false; }
    });
    dlg.append(h("h2", {}, "Turn off two-step sign-in?"), h("p", {}, "Your account is then protected by the password alone."), form,
      h("div", { class: "actions", style: "justify-content:flex-end" }, close, h("button", { class: "btn danger", type: "button", onclick: () => form.requestSubmit() }, "Turn off")));
    return;
  }
  dlg.append(h("h2", {}, "Turn on two-step sign-in"), h("p", { class: "muted" }, "Loading…"));
  try {
    const body = await mfaSetupBody((codes) => { state.me.mfa_enabled = true; dlg.replaceChildren(...recoveryView(codes, () => { closeOverlays(); render(); })); });
    dlg.replaceChildren(h("h2", {}, "Turn on two-step sign-in"), ...body, h("div", { class: "actions", style: "justify-content:flex-end" }, close));
    dlg.querySelector("input[name=code]").focus();
  } catch (ex) { dlg.replaceChildren(h("h2", {}, "Two-step sign-in"), h("div", { class: "form-error" }, ex.message), close); }
}

(async function boot() {
  try {
    const r = await api("/api/auth/me", { quiet401: true });
    await signedIn(r.user);
  } catch {
    renderLogin();
  }
})();
