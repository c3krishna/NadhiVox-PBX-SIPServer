#!/usr/bin/env python3
"""
CRM webhook worker.

Polls pbx_webhook_event and POSTs JSON to pbx_gateway_settings.webhook_url.
Never runs inside sipgw_app. HMAC-SHA256 of the body is sent as
X-SIPGW-Signature: sha256=<hex> when webhook_secret is set.

Env overrides: SIPGW_DB, WEBHOOK_URL, WEBHOOK_SECRET, WEBHOOK_POLL_SECONDS
"""
from __future__ import print_function

import hashlib
import hmac
import json
import os
import sys
import time
import urllib.error
import urllib.request

try:
    import psycopg2
    import psycopg2.extras
except ImportError:
    sys.stderr.write("crm_webhook: install psycopg2-binary\n")
    sys.exit(1)

CONN = os.environ.get(
    "SIPGW_DB",
    "host=127.0.0.1 port=5432 user=sipgw password=sipgwtest dbname=sipgw",
)
POLL = int(os.environ.get("WEBHOOK_POLL_SECONDS", "5"))


def load_settings(cur):
    cur.execute(
        "SELECT webhook_url, webhook_secret FROM pbx_gateway_settings WHERE settings_id = 1"
    )
    row = cur.fetchone() or {}
    url = os.environ.get("WEBHOOK_URL") or (row.get("webhook_url") or "")
    secret = os.environ.get("WEBHOOK_SECRET")
    if secret is None:
        secret = row.get("webhook_secret") or ""
    return url.strip(), secret


def enrich(cur, row):
    duration = 0
    rec = row["recording_path"] or ""
    disp = row["disposition"] or ""
    if row["event_type"] == "call.end" or not rec:
        cur.execute(
            "SELECT duration_sec, disposition, recording_path FROM pbx_cdr "
            "WHERE call_id = %s ORDER BY cdr_id DESC LIMIT 1",
            (row["call_id"],),
        )
        cdr = cur.fetchone()
        if cdr:
            duration = cdr["duration_sec"] or 0
            if not disp:
                disp = cdr["disposition"] or ""
            if not rec:
                rec = cdr["recording_path"] or ""
    if not rec:
        cur.execute(
            "SELECT audio_path FROM pbx_recording WHERE call_id = %s "
            "ORDER BY recording_id DESC LIMIT 1",
            (row["call_id"],),
        )
        r = cur.fetchone()
        if r:
            rec = r["audio_path"] or ""
    return duration, rec, disp


def post_event(url, secret, payload):
    body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
    req = urllib.request.Request(url, data=body, method="POST")
    req.add_header("Content-Type", "application/json")
    req.add_header("X-SIPGW-Event", payload["event"])
    req.add_header("X-SIPGW-Event-Id", str(payload["event_id"]))
    if secret:
        sig = hmac.new(secret.encode("utf-8"), body, hashlib.sha256).hexdigest()
        req.add_header("X-SIPGW-Signature", "sha256=" + sig)
    with urllib.request.urlopen(req, timeout=15) as r:
        return r.getcode()


def loop():
    while True:
        try:
            with psycopg2.connect(CONN) as c:
                with c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
                    url, secret = load_settings(cur)
                    if not url:
                        time.sleep(POLL)
                        continue
                    cur.execute(
                        """SELECT event_id, event_type, call_id, caller, callee,
                                  disposition, recording_path, created_at
                           FROM pbx_webhook_event
                           WHERE delivered = FALSE AND attempts < 8
                           ORDER BY event_id LIMIT 16"""
                    )
                    rows = list(cur.fetchall())
                    for row in rows:
                        duration, rec, disp = enrich(cur, row)
                        payload = {
                            "event": row["event_type"],
                            "event_id": row["event_id"],
                            "tenant_id": 1,
                            "call_id": row["call_id"],
                            "caller": row["caller"],
                            "callee": row["callee"],
                            "disposition": disp,
                            "duration_sec": duration,
                            "recording_path": rec,
                            "ts": row["created_at"].isoformat()
                            if row["created_at"] else "",
                        }
                        try:
                            code = post_event(url, secret, payload)
                            cur.execute(
                                "UPDATE pbx_webhook_event SET delivered=TRUE, "
                                "delivered_at=now(), attempts=attempts+1, last_error='' "
                                "WHERE event_id=%s",
                                (row["event_id"],),
                            )
                            print("webhook %s %s -> %s" % (
                                row["event_id"], row["event_type"], code), flush=True)
                        except (urllib.error.URLError, OSError, ValueError) as e:
                            cur.execute(
                                "UPDATE pbx_webhook_event SET attempts=attempts+1, "
                                "last_error=%s WHERE event_id=%s",
                                (str(e)[:500], row["event_id"]),
                            )
                            print("webhook %s failed: %s" % (row["event_id"], e),
                                  flush=True)
                    c.commit()
        except Exception as e:
            print("crm_webhook error:", e, flush=True)
        time.sleep(POLL)


if __name__ == "__main__":
    print("crm_webhook polling every %ss" % POLL, flush=True)
    loop()
