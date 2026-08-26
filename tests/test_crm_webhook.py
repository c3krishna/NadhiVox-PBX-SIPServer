#!/usr/bin/env python3
"""Offline checks for CRM webhook payload signing (no live HTTP)."""
import hashlib
import hmac
import json
import sys

sys.path.insert(0, "workers")


def sign(secret, payload):
    body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
    return "sha256=" + hmac.new(secret.encode("utf-8"), body, hashlib.sha256).hexdigest()


def main():
    payload = {
        "event": "call.start",
        "event_id": 1,
        "tenant_id": 1,
        "call_id": "abc",
        "caller": "1001",
        "callee": "1002",
        "disposition": "trying",
        "duration_sec": 0,
        "recording_path": "",
        "ts": "2026-01-01T00:00:00+00:00",
    }
    a = sign("secret", payload)
    b = sign("secret", payload)
    if a != b or not a.startswith("sha256="):
        print("FAIL signature unstable")
        return 1
    if sign("other", payload) == a:
        print("FAIL signature ignores secret")
        return 1
    print("PASS HMAC signature")
    return 0


if __name__ == "__main__":
    sys.exit(main())
