#!/usr/bin/env python3
"""
VM-to-email + optional AI summary worker.

Runs beside sipgw_app (never on the SIP thread). Polls new rows in
pbx_voicemail_message, optionally POSTs the WAV to STT then LLM, stores
transcript/summary, and emails the mailbox if pbx_voicemail_box.email is set.

Env (overrides pbx_gateway_settings):
  SIPGW_DB, SMTP_HOST, SMTP_PORT, SMTP_USER, SMTP_PASS, SMTP_FROM,
  SMTP_TLS, STT_URL, LLM_URL, VM_POLL_SECONDS
"""
from __future__ import print_function

import email.mime.application
import email.mime.multipart
import email.mime.text
import json
import os
import smtplib
import sys
import time
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
try:
    import miniai_client
except ImportError:
    miniai_client = None

try:
    import psycopg2
    import psycopg2.extras
except ImportError:
    sys.stderr.write("vm_notify: install psycopg2-binary\n")
    sys.exit(1)

CONN = os.environ.get(
    "SIPGW_DB",
    "host=127.0.0.1 port=5432 user=sipgw password=sipgwtest dbname=sipgw",
)
POLL = int(os.environ.get("VM_POLL_SECONDS", "8"))


def env_or(row, key, env_name, default=""):
    v = os.environ.get(env_name)
    if v is not None and v != "":
        return v
    if row and row.get(key) is not None:
        return str(row.get(key) or "")
    return default


def load_settings(cur):
    cur.execute(
        "SELECT smtp_host, smtp_port, smtp_user, smtp_pass, smtp_from, smtp_tls, "
        "stt_url, llm_url, llm_model FROM pbx_gateway_settings WHERE settings_id = 1"
    )
    row = cur.fetchone() or {}
    return {
        "smtp_host": env_or(row, "smtp_host", "SMTP_HOST"),
        "smtp_port": int(env_or(row, "smtp_port", "SMTP_PORT", "587") or 587),
        "smtp_user": env_or(row, "smtp_user", "SMTP_USER"),
        "smtp_pass": env_or(row, "smtp_pass", "SMTP_PASS"),
        "smtp_from": env_or(row, "smtp_from", "SMTP_FROM"),
        "smtp_tls": env_or(row, "smtp_tls", "SMTP_TLS", "1") not in ("0", "false", "False"),
        "stt_url": env_or(row, "stt_url", "STT_URL"),
        "llm_url": env_or(row, "llm_url", "LLM_URL"),
        "llm_model": env_or(row, "llm_model", "LLM_MODEL", "qwen2.5:7b-instruct-q4_K_M"),
    }


def http_post(url, body, content_type, timeout=20):
    req = urllib.request.Request(url, data=body, method="POST")
    req.add_header("Content-Type", content_type)
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def transcribe(stt_url, wav_path):
    if not stt_url or not wav_path or not os.path.isfile(wav_path):
        return ""
    if stt_url.startswith("ws://") and miniai_client:
        try:
            return miniai_client.stt_transcribe_wav(stt_url, wav_path)
        except Exception as e:
            print("stt ws failed:", e, flush=True)
            return ""
    with open(wav_path, "rb") as f:
        data = f.read()
    try:
        raw = http_post(stt_url, data, "audio/wav")
    except (urllib.error.URLError, OSError) as e:
        print("stt failed:", e, flush=True)
        return ""
    text = raw.decode("utf-8", "replace").strip()
    if text.startswith("{"):
        try:
            obj = json.loads(text)
            return (obj.get("text") or obj.get("transcript") or "").strip()
        except ValueError:
            return text
    return text


def summarize(llm_url, transcript, model="qwen2.5:7b-instruct-q4_K_M"):
    if not llm_url or not transcript:
        return ""
    if miniai_client and (":11434" in llm_url or llm_url.rstrip("/").endswith("11434")):
        prompt = "Summarize this voicemail in two short sentences:\n" + transcript
        return miniai_client.llm_complete(llm_url, prompt, model)
    payload = json.dumps({"text": transcript, "task": "summarize_voicemail"}).encode()
    try:
        raw = http_post(llm_url, payload, "application/json")
    except (urllib.error.URLError, OSError) as e:
        print("llm failed:", e, flush=True)
        return ""
    text = raw.decode("utf-8", "replace").strip()
    if text.startswith("{"):
        try:
            obj = json.loads(text)
            return (obj.get("summary") or obj.get("text") or obj.get("response") or "").strip()
        except ValueError:
            return text
    return text


def send_mail(cfg, to_addr, subject, body, wav_path):
    if not cfg["smtp_host"] or not to_addr:
        return False
    frm = cfg["smtp_from"] or cfg["smtp_user"] or "sipgw@localhost"
    msg = email.mime.multipart.MIMEMultipart()
    msg["From"] = frm
    msg["To"] = to_addr
    msg["Subject"] = subject
    msg.attach(email.mime.text.MIMEText(body, "plain", "utf-8"))
    if wav_path and os.path.isfile(wav_path):
        with open(wav_path, "rb") as f:
            part = email.mime.application.MIMEApplication(f.read(), Name=os.path.basename(wav_path))
        part["Content-Disposition"] = 'attachment; filename="%s"' % os.path.basename(wav_path)
        msg.attach(part)
    try:
        smtp = smtplib.SMTP(cfg["smtp_host"], cfg["smtp_port"], timeout=20)
        if cfg["smtp_tls"]:
            smtp.starttls()
        if cfg["smtp_user"]:
            smtp.login(cfg["smtp_user"], cfg["smtp_pass"])
        smtp.sendmail(frm, [to_addr], msg.as_string())
        smtp.quit()
        return True
    except (smtplib.SMTPException, OSError) as e:
        print("smtp failed:", e, flush=True)
        return False


def process_one(cur, cfg, row):
    mid = row["message_id"]
    wav = row["audio_path"] or ""
    transcript = row["transcript"] or ""
    summary = row["summary"] or ""
    if not transcript:
        transcript = transcribe(cfg["stt_url"], wav)
    if transcript and not summary:
        summary = summarize(cfg["llm_url"], transcript, cfg.get("llm_model") or "llama3.2")
    cur.execute(
        "UPDATE pbx_voicemail_message SET transcript=%s, summary=%s WHERE message_id=%s",
        (transcript, summary, mid),
    )
    to_addr = (row["email"] or "").strip()
    mailed = False
    if to_addr and not row["email_sent"]:
        body = "New voicemail from %s (%ss).\n" % (row["caller"] or "unknown", row["duration_sec"] or 0)
        if summary:
            body += "\nSummary:\n%s\n" % summary
        if transcript:
            body += "\nTranscript:\n%s\n" % transcript
        mailed = send_mail(cfg, to_addr, "Voicemail for %s" % (row["mailbox"] or ""), body, wav)
        if mailed:
            cur.execute(
                "UPDATE pbx_voicemail_message SET email_sent=TRUE WHERE message_id=%s",
                (mid,),
            )
    print("vm %s mailbox=%s stt=%d summary=%d email=%s" % (
        mid, row["mailbox"], 1 if transcript else 0, 1 if summary else 0,
        "sent" if mailed else ("skipped" if not to_addr else "failed")), flush=True)


def loop():
    while True:
        try:
            with psycopg2.connect(CONN) as c:
                with c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
                    cfg = load_settings(cur)
                    if cfg["stt_url"]:
                        cur.execute(
                            """SELECT m.message_id, m.caller, m.audio_path, m.duration_sec,
                                      m.transcript, m.summary, m.email_sent,
                                      b.mailbox, b.email
                               FROM pbx_voicemail_message m
                               JOIN pbx_voicemail_box b ON b.box_id = m.box_id
                               WHERE m.email_sent = FALSE OR m.transcript = ''
                               ORDER BY m.message_id
                               LIMIT 8"""
                        )
                    else:
                        cur.execute(
                            """SELECT m.message_id, m.caller, m.audio_path, m.duration_sec,
                                      m.transcript, m.summary, m.email_sent,
                                      b.mailbox, b.email
                               FROM pbx_voicemail_message m
                               JOIN pbx_voicemail_box b ON b.box_id = m.box_id
                               WHERE m.email_sent = FALSE AND b.email <> ''
                               ORDER BY m.message_id
                               LIMIT 8"""
                        )
                    rows = list(cur.fetchall())
                    for row in rows:
                        # Nothing to do when there is no STT and no mailbox email.
                        if not cfg["stt_url"] and not (row["email"] or "").strip():
                            continue
                        if (row["email_sent"] and (row["transcript"] or "")
                                and not cfg["stt_url"]):
                            continue
                        process_one(cur, cfg, row)
                    c.commit()
        except Exception as e:
            print("vm_notify error:", e, flush=True)
        time.sleep(POLL)


if __name__ == "__main__":
    print("vm_notify polling every %ss" % POLL, flush=True)
    loop()
