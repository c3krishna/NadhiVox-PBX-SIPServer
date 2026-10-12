"""PBX admin: sign-in, roles and tenant isolation against a real PostgreSQL (tests/run_admin_tests.sh starts one).

Tenant A and tenant B each have one admin and one of everything. A tenant admin must see only their own rows, must be
refused (403) when asking for another tenant, and must get 404 - with the row untouched - when changing or deleting
another tenant's row by id.
"""
import os

import psycopg2
import pytest
from fastapi.testclient import TestClient

os.environ.setdefault("SIPGW_ADMIN_TOKEN", "t" * 48)

from admin import auth  # noqa: E402
from admin.app import app  # noqa: E402

SERVICE = {"Authorization": "Bearer " + "t" * 48}
CSRF = {"X-PBX-Admin": "1"}
PW = "Correct-Horse-9-Battery"
OWNER_SECRET = "JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP"


def sql(q, args=()):
    with psycopg2.connect(auth.CONN) as c, c.cursor() as cur:
        cur.execute(q, args)
        out = cur.fetchall() if cur.description else None
        c.commit()
        return out


@pytest.fixture(scope="module")
def ids():
    auth.migrate()
    for t in ("pbx_admin_session", "pbx_admin_audit", "pbx_admin_user", "pbx_voicemail_message", "pbx_voicemail_box",
              "pbx_ivr_option", "pbx_ivr_menu", "pbx_voicebot", "pbx_sip_trunk", "pbx_did", "pbx_extension", "pbx_cdr",
              "pbx_recording", "pbx_webhook_event", "pbx_binding", "pbx_holiday", "pbx_queue_member", "pbx_queue",
              "pbx_feature_code", "pbx_tenant"):
        sql(f"DELETE FROM {t}")
    out = {}
    for key, domain in (("a", "a.test"), ("b", "b.test")):
        tid = sql("INSERT INTO pbx_tenant (tenant_name, sip_domain, max_agents) VALUES (%s,%s,50) RETURNING tenant_id",
                  (f"Tenant {key.upper()}", domain))[0][0]
        out[key] = {
            "tid": tid,
            "ext": sql("INSERT INTO pbx_extension (tenant_id, extension, sip_domain, realm, enabled) VALUES (%s,'1001',%s,%s,TRUE) RETURNING extension_id", (tid, domain, domain))[0][0],
            "did": sql("INSERT INTO pbx_did (tenant_id, did, destination_type, destination) VALUES (%s,%s,'extension','1001') RETURNING did_id", (tid, f"9180000{key}")) [0][0],
            "trunk": sql("INSERT INTO pbx_sip_trunk (tenant_id, name, sip_proxy_host, auth_password) VALUES (%s,%s,%s,'s3cret') RETURNING trunk_id", (tid, f"trunk-{key}", f"sip.{key}-carrier.test"))[0][0],
            "box": sql("INSERT INTO pbx_voicemail_box (tenant_id, mailbox, pin_hash, email) VALUES (%s,'1001','1234',%s) RETURNING box_id", (tid, f"vm@{domain}"))[0][0],
        }
        sql("INSERT INTO pbx_voicebot (tenant_id, name) VALUES (%s,%s)", (tid, f"bot-{key}"))
        sql("INSERT INTO pbx_ivr_menu (tenant_id, name) VALUES (%s,%s)", (tid, f"menu-{key}"))
        sql("INSERT INTO pbx_cdr (tenant_id, call_id, caller, callee, started_at) VALUES (%s,%s,'1001','1002',now())", (tid, f"cdr-{key}"))
        sql("INSERT INTO pbx_recording (tenant_id, call_id, caller, callee, audio_path) VALUES (%s,%s,'1001','1002','/x.wav')", (tid, f"rec-{key}"))
        sql("INSERT INTO pbx_webhook_event (tenant_id, event_type, call_id) VALUES (%s,'call.end',%s)", (tid, f"wh-{key}"))
        sql("INSERT INTO pbx_holiday (tenant_id, holiday_date, name) VALUES (%s, current_date, %s)", (tid, f"hol-{key}"))
        sql("INSERT INTO pbx_queue (tenant_id, name) VALUES (%s,%s)", (tid, f"queue-{key}"))
        sql("INSERT INTO pbx_binding (aor, contact_uri, transport, source_ip, source_port, expires_at) VALUES (%s,'sip:x@1.2.3.4','UDP','1.2.3.4',5060, now() + interval '1 hour')", (f"1001@{domain}",))
        vm = sql("INSERT INTO pbx_voicemail_message (box_id, caller, audio_path) VALUES (%s,'99','/vm.wav') RETURNING message_id", (out[key]["box"],))
        sql("INSERT INTO pbx_admin_user (email, name, role, tenant_id, password_hash, must_change_password) VALUES (%s,%s,'tenant_admin',%s,%s,FALSE)",
            (f"admin@{domain}", f"Admin {key.upper()}", tid, auth.hash_password(PW)))
        out[key]["vm"] = vm[0][0]
    # the platform owner has two-step sign-in on (required for platform admins)
    sql("""INSERT INTO pbx_admin_user (email, name, role, password_hash, must_change_password, totp_secret, totp_enabled)
           VALUES ('owner@platform.test','Owner','super_admin',%s,FALSE,%s,TRUE)""", (auth.hash_password(PW), OWNER_SECRET))
    return out


def now_code(secret):
    import time
    return auth.totp_code(secret, int(time.time() // 30))


def client(email=None, password=PW):
    c = TestClient(app, base_url="https://testserver")
    if email:
        r = c.post("/api/auth/login", json={"email": email, "password": password})
        assert r.status_code == 200, r.text
        if r.json()["user"]["mfa_pending"]:
            # tests sign the owner in many times within one 30 s step: forget the last used step first
            sql("UPDATE pbx_admin_user SET totp_last_step=0 WHERE lower(email)=%s", (email,))
            secret = sql("SELECT totp_secret FROM pbx_admin_user WHERE lower(email)=%s", (email,))[0][0]
            v = c.post("/api/auth/mfa/verify", json={"code": now_code(secret)}, headers=CSRF)
            assert v.status_code == 200, v.text
    return c


LISTS = ["agents", "dids", "trunks", "voicebots", "ivr", "cdr", "recordings", "bindings", "queues", "holidays",
         "mailboxes", "voicemail", "webhooks", "audit", "users", "tenants"]


def test_everything_needs_sign_in(ids):
    c = client()
    for name in LISTS + ["overview", "settings"]:
        assert c.get(f"/api/{name}").status_code == 401, name
    assert c.get("/api/auth/me").status_code == 401
    assert c.get("/api/health").status_code == 200


def test_wrong_password_and_generic_error(ids):
    c = client()
    r1 = c.post("/api/auth/login", json={"email": "admin@a.test", "password": "nope"})
    r2 = c.post("/api/auth/login", json={"email": "nobody@a.test", "password": "nope"})
    assert r1.status_code == r2.status_code == 401
    assert r1.json() == r2.json()


def test_session_cookie_flags(ids):
    c = TestClient(app, base_url="https://testserver")
    r = c.post("/api/auth/login", json={"email": "admin@a.test", "password": PW})
    cookie = r.headers["set-cookie"].lower()
    assert "httponly" in cookie and "secure" in cookie and "samesite=strict" in cookie


def test_tenant_admin_sees_only_own_rows(ids):
    c = client("admin@a.test")
    a, b = ids["a"]["tid"], ids["b"]["tid"]
    for name in LISTS:
        data = c.get(f"/api/{name}").json()
        assert isinstance(data, list) and data, name
        for row in data:
            if "tenant_id" in row:
                assert row["tenant_id"] == a, (name, row)
        assert "b.test" not in str(data) and "Tenant B" not in str(data), name
    assert all(r["aor"].endswith("@a.test") for r in c.get("/api/bindings").json())
    ov = c.get("/api/overview").json()
    assert ov["extensions"] == 1 and ov["registered"] == 1 and ov["tenants"] == 1
    assert c.get("/api/auth/me").json()["user"]["tenant"]["tenant_id"] == a
    assert b != a


def test_tenant_admin_cannot_ask_for_another_tenant(ids):
    c = client("admin@a.test")
    for name in LISTS + ["overview"]:
        if name == "tenants":
            continue
        assert c.get(f"/api/{name}?tenant_id={ids['b']['tid']}").status_code == 403, name


def test_tenant_admin_cannot_change_another_tenants_rows(ids):
    c = client("admin@a.test")
    b = ids["b"]
    h = CSRF
    assert c.put("/api/agents", json={"extension_id": b["ext"], "dnd": True, "password": "x"}, headers=h).status_code == 404
    assert c.delete(f"/api/agents?extension_id={b['ext']}", headers=h).status_code == 404
    assert c.put("/api/dids", json={"did_id": b["did"], "did": "1", "destination_type": "extension", "destination": "1"}, headers=h).status_code == 404
    assert c.delete(f"/api/dids?did_id={b['did']}", headers=h).status_code == 404
    assert c.put("/api/trunks", json={"trunk_id": b["trunk"], "name": "x", "sip_proxy_host": "evil.test"}, headers=h).status_code == 404
    assert c.delete(f"/api/trunks?trunk_id={b['trunk']}", headers=h).status_code == 404
    assert c.put("/api/mailboxes", json={"box_id": b["box"], "email": "evil@a.test", "pin": "0000"}, headers=h).status_code == 404
    # B's rows are untouched
    assert sql("SELECT dnd FROM pbx_extension WHERE extension_id=%s", (b["ext"],))[0][0] is False
    assert sql("SELECT did FROM pbx_did WHERE did_id=%s", (b["did"],))[0][0] == "9180000b"
    assert sql("SELECT sip_proxy_host FROM pbx_sip_trunk WHERE trunk_id=%s", (b["trunk"],))[0][0] == "sip.b-carrier.test"
    assert sql("SELECT email, pin_hash FROM pbx_voicemail_box WHERE box_id=%s", (b["box"],))[0] == ("vm@b.test", "1234")


def test_tenant_admin_cannot_create_in_another_tenant(ids):
    c = client("admin@a.test")
    b = ids["b"]["tid"]
    for path, body in (("/api/agents", {"tenant_id": b, "extension": "1500"}),
                       ("/api/dids", {"tenant_id": b, "did": "555", "destination_type": "extension", "destination": "1"}),
                       ("/api/trunks", {"tenant_id": b, "name": "x", "sip_proxy_host": "x.test"}),
                       ("/api/voicebots", {"tenant_id": b, "name": "x"}),
                       ("/api/ivr", {"tenant_id": b, "name": "x"}),
                       ("/api/dids/upload", {"tenant_id": b, "csv": "777,1001"}),
                       ("/api/users", {"tenant_id": b, "email": "x@b.test"})):
        assert c.post(path, json=body, headers=CSRF).status_code == 403, path


def test_extension_always_on_own_domain(ids):
    c = client("admin@a.test")
    r = c.post("/api/agents", json={"extension": "1600", "sip_domain": "b.test", "password": "Pw-123456789"}, headers=CSRF)
    assert r.status_code == 200, r.text
    assert sql("SELECT tenant_id, sip_domain, realm FROM pbx_extension WHERE extension_id=%s", (r.json()["extension_id"],))[0] == (ids["a"]["tid"], "a.test", "a.test")
    assert c.post("/api/agents", json={"extension": "1600"}, headers=CSRF).status_code == 409
    assert c.post("/api/agents", json={"extension": "12ab"}, headers=CSRF).status_code == 400


def test_numbers_and_carriers_cannot_be_taken_from_another_tenant(ids):
    c = client("admin@a.test")
    assert c.post("/api/dids", json={"did": "9180000b", "destination_type": "extension", "destination": "1001"}, headers=CSRF).status_code == 409
    up = c.post("/api/dids/upload", json={"csv": "9180000b,1001\n9180000z,1001"}, headers=CSRF).json()
    assert up["created"] == 1 and len(up["errors"]) == 1
    assert c.post("/api/trunks", json={"name": "steal", "sip_proxy_host": "SIP.B-CARRIER.TEST"}, headers=CSRF).status_code == 409
    assert sql("SELECT COUNT(*) FROM pbx_did WHERE did='9180000b'")[0][0] == 1


def test_platform_only_things(ids):
    c = client("admin@a.test")
    assert c.get("/api/settings").status_code == 403
    assert c.put("/api/settings", json={}, headers=CSRF).status_code == 403
    assert c.post("/api/tenants", json={"tenant_name": "x", "sip_domain": "x.test"}, headers=CSRF).status_code == 403
    assert c.put("/api/tenants", json={"tenant_id": ids["a"]["tid"], "max_agents": 9999}, headers=CSRF).status_code == 403
    assert c.post("/api/users", json={"email": "boss@a.test", "role": "super_admin"}, headers=CSRF).status_code == 403
    # voicebot speech URLs are platform-only: a tenant's are dropped
    r = c.post("/api/voicebots", json={"name": "b2", "stt_url": "http://127.0.0.1:5432", "tts_url": "http://169.254.169.254/"}, headers=CSRF)
    assert r.status_code == 200 and r.json()["stt_url"] == "" and r.json()["tts_url"] == ""


def test_tenant_admin_manages_only_own_admins(ids):
    c = client("admin@a.test")
    users = c.get("/api/users").json()
    assert {u["email"] for u in users} == {"admin@a.test"}
    b_admin = sql("SELECT user_id FROM pbx_admin_user WHERE email='admin@b.test'")[0][0]
    owner = sql("SELECT user_id FROM pbx_admin_user WHERE email='owner@platform.test'")[0][0]
    for uid in (b_admin, owner):
        assert c.post("/api/users/reset", json={"user_id": uid}, headers=CSRF).status_code == 404
        assert c.put("/api/users", json={"user_id": uid, "enabled": False}, headers=CSRF).status_code == 404
        assert c.delete(f"/api/users?user_id={uid}", headers=CSRF).status_code == 404
    r = c.post("/api/users", json={"email": "second@a.test", "name": "Second"}, headers=CSRF)
    assert r.status_code == 200 and len(r.json()["temporary_password"]) >= 12
    assert sql("SELECT tenant_id, role, must_change_password FROM pbx_admin_user WHERE email='second@a.test'")[0] == (ids["a"]["tid"], "tenant_admin", True)


def test_first_sign_in_must_change_password(ids):
    owner = client("owner@platform.test")
    temp = owner.post("/api/users", json={"email": "new@b.test", "tenant_id": ids["b"]["tid"]}, headers=CSRF).json()["temporary_password"]
    c = client("new@b.test", temp)
    assert c.get("/api/auth/me").json()["user"]["must_change_password"] is True
    assert c.get("/api/agents").status_code == 403
    assert c.post("/api/auth/password", json={"current": temp, "new": "short"}, headers=CSRF).status_code == 400
    assert c.post("/api/auth/password", json={"current": temp, "new": "Brand-New-Pass-42"}, headers=CSRF).status_code == 200
    assert c.get("/api/agents").status_code == 200
    assert all(r["tenant_id"] == ids["b"]["tid"] for r in c.get("/api/agents").json())


def test_changes_need_the_csrf_header(ids):
    c = client("admin@a.test")
    assert c.post("/api/agents", json={"extension": "1700"}).status_code == 403
    assert c.post("/api/agents", json={"extension": "1700"}, headers=CSRF).status_code == 200


def test_platform_owner_sees_all_and_filters(ids):
    c = client("owner@platform.test")
    tids = {r["tenant_id"] for r in c.get("/api/agents").json()}
    assert {ids["a"]["tid"], ids["b"]["tid"]} <= tids
    only_b = c.get(f"/api/dids?tenant_id={ids['b']['tid']}").json()
    assert only_b and all(r["tenant_id"] == ids["b"]["tid"] for r in only_b)
    assert c.get("/api/settings").status_code == 200
    r = c.post("/api/tenants", json={"tenant_name": "Tenant C", "sip_domain": "c.test"}, headers=CSRF)
    assert r.status_code == 200
    assert sql("SELECT COUNT(*) FROM pbx_feature_code WHERE tenant_id=%s", (r.json()["tenant_id"],))[0][0] == 10
    assert c.post("/api/tenants", json={"tenant_name": "Dup", "sip_domain": "C.TEST"}, headers=CSRF).status_code == 409


def test_service_token_for_webmail(ids):
    c = TestClient(app, base_url="https://testserver")
    tenants = c.get("/api/tenants", headers=SERVICE).json()
    assert {"a.test", "b.test"} <= {t["sip_domain"] for t in tenants}
    r = c.post("/api/agents", headers=SERVICE, json={"tenant_id": ids["b"]["tid"], "extension": "2001", "sip_domain": "b.test",
                                                    "password": "x" * 48, "webrtc_allowed": True})
    assert r.status_code == 200 and "extension_id" in r.json()
    assert c.get("/api/tenants", headers={"Authorization": "Bearer wrong"}).status_code == 403
    assert c.get("/api/auth/me", headers=SERVICE).status_code == 401


def test_disabled_tenant_signs_its_admins_out(ids):
    owner = client("owner@platform.test")
    tenant_c = sql("SELECT tenant_id FROM pbx_tenant WHERE sip_domain='c.test'")[0][0]
    temp = owner.post("/api/users", json={"email": "admin@c.test", "tenant_id": tenant_c}, headers=CSRF).json()["temporary_password"]
    c = client("admin@c.test", temp)
    assert c.get("/api/auth/me").status_code == 200
    owner.put("/api/tenants", json={"tenant_id": tenant_c, "enabled": False}, headers=CSRF)
    assert c.get("/api/auth/me").status_code == 401
    assert TestClient(app, base_url="https://testserver").post("/api/auth/login", json={"email": "admin@c.test", "password": temp}).status_code == 401


def test_lockout_after_repeated_wrong_passwords(ids):
    auth._ip_attempts.clear()
    c = TestClient(app, base_url="https://testserver")
    for _ in range(auth.MAX_FAILED):
        assert c.post("/api/auth/login", json={"email": "admin@b.test", "password": "wrong"}).status_code == 401
    assert c.post("/api/auth/login", json={"email": "admin@b.test", "password": PW}).status_code == 423
    sql("UPDATE pbx_admin_user SET failed_logins=0, locked_until=NULL WHERE email='admin@b.test'")
    auth._ip_attempts.clear()


def test_every_change_is_audited(ids):
    actions = {r[0] for r in sql("SELECT action FROM pbx_admin_audit")}
    assert {"auth.login", "extension.create", "user.create", "tenant.create", "did.upload"} <= actions
    a_rows = client("admin@a.test").get("/api/audit").json()
    assert a_rows and all(r["tenant_id"] == ids["a"]["tid"] for r in a_rows)


# ---- two-step sign-in --------------------------------------------------------------------------------------------------

def test_new_platform_admin_must_set_up_two_step(ids):
    owner = client("owner@platform.test")
    temp = owner.post("/api/users", json={"email": "second-owner@platform.test", "role": "super_admin"}, headers=CSRF).json()["temporary_password"]
    c = client("second-owner@platform.test", temp)
    assert c.post("/api/auth/password", json={"current": temp, "new": "Second-Owner-Pass-1"}, headers=CSRF).status_code == 200
    me = c.get("/api/auth/me").json()["user"]
    assert me["mfa_setup_required"] is True and me["mfa_enabled"] is False
    assert c.get("/api/agents").status_code == 403            # nothing before two-step sign-in is set up
    setup = c.post("/api/auth/mfa/setup", headers=CSRF).json()
    assert setup["qr"].startswith("data:image/svg+xml;base64,") and "secret=" in setup["otpauth_uri"]
    secret = setup["secret"].replace(" ", "")
    assert c.post("/api/auth/mfa/enable", json={"code": "000000"}, headers=CSRF).status_code == 400
    r = c.post("/api/auth/mfa/enable", json={"code": now_code(secret)}, headers=CSRF)
    assert r.status_code == 200 and len(r.json()["recovery_codes"]) == 10
    assert c.get("/api/agents").status_code == 200
    # platform admins cannot turn it off
    assert c.post("/api/auth/mfa/disable", json={"password": "Second-Owner-Pass-1"}, headers=CSRF).status_code == 400


def test_sign_in_needs_the_code_and_codes_work_once(ids):
    sql("UPDATE pbx_admin_user SET totp_last_step=0 WHERE email='owner@platform.test'")
    c = TestClient(app, base_url="https://testserver")
    r = c.post("/api/auth/login", json={"email": "owner@platform.test", "password": PW})
    assert r.json()["user"]["mfa_pending"] is True
    assert c.get("/api/agents").status_code == 403
    assert c.post("/api/auth/mfa/verify", json={"code": "123456"}, headers=CSRF).status_code == 400
    code = now_code(OWNER_SECRET)
    assert c.post("/api/auth/mfa/verify", json={"code": code}, headers=CSRF).status_code == 200
    assert c.get("/api/agents").status_code == 200
    # the same code cannot open a second session
    c2 = TestClient(app, base_url="https://testserver")
    c2.post("/api/auth/login", json={"email": "owner@platform.test", "password": PW})
    assert c2.post("/api/auth/mfa/verify", json={"code": code}, headers=CSRF).status_code == 400


def test_recovery_codes_and_wrong_code_limit(ids):
    owner = client("owner@platform.test")
    temp = owner.post("/api/users", json={"email": "mfa@a.test", "tenant_id": ids["a"]["tid"]}, headers=CSRF).json()["temporary_password"]
    t = client("mfa@a.test", temp)
    t.post("/api/auth/password", json={"current": temp, "new": "Tenant-Mfa-Pass-77"}, headers=CSRF)
    assert t.get("/api/auth/me").json()["user"]["mfa_setup_required"] is False      # optional for tenant admins
    secret = t.post("/api/auth/mfa/setup", headers=CSRF).json()["secret"].replace(" ", "")
    codes = t.post("/api/auth/mfa/enable", json={"code": now_code(secret)}, headers=CSRF).json()["recovery_codes"]
    # a recovery code signs in once
    for expected in (200, 400):
        c = TestClient(app, base_url="https://testserver")
        c.post("/api/auth/login", json={"email": "mfa@a.test", "password": "Tenant-Mfa-Pass-77"})
        assert c.post("/api/auth/mfa/verify", json={"code": codes[0].upper()}, headers=CSRF).status_code == expected
    # 5 wrong codes end the session
    c = TestClient(app, base_url="https://testserver")
    c.post("/api/auth/login", json={"email": "mfa@a.test", "password": "Tenant-Mfa-Pass-77"})
    statuses = [c.post("/api/auth/mfa/verify", json={"code": "000001"}, headers=CSRF).status_code for _ in range(auth.MFA_MAX_FAILURES)]
    assert statuses[-1] == 401 and c.get("/api/auth/me").status_code == 401
    # a tenant admin may turn it off again, with their password
    t2 = TestClient(app, base_url="https://testserver")
    t2.post("/api/auth/login", json={"email": "mfa@a.test", "password": "Tenant-Mfa-Pass-77"})
    t2.post("/api/auth/mfa/verify", json={"code": codes[1]}, headers=CSRF)
    assert t2.post("/api/auth/mfa/disable", json={"password": "wrong"}, headers=CSRF).status_code == 400
    assert t2.post("/api/auth/mfa/disable", json={"password": "Tenant-Mfa-Pass-77"}, headers=CSRF).status_code == 200


def test_only_the_platform_resets_two_step(ids):
    uid = sql("SELECT user_id FROM pbx_admin_user WHERE email='mfa@a.test'")[0][0]
    sql("UPDATE pbx_admin_user SET totp_enabled=TRUE, totp_secret=%s WHERE user_id=%s", (OWNER_SECRET, uid))
    a = client("admin@a.test")
    assert a.post("/api/users/reset-mfa", json={"user_id": uid}, headers=CSRF).status_code == 403
    owner = client("owner@platform.test")
    assert owner.post("/api/users/reset-mfa", json={"user_id": uid}, headers=CSRF).status_code == 200
    assert sql("SELECT totp_enabled, totp_secret FROM pbx_admin_user WHERE user_id=%s", (uid,))[0] == (False, None)


# ---- mailbox <-> extension -------------------------------------------------------------------------------------------

def test_extension_numbers_and_emails(ids):
    c = client("admin@a.test")
    r = c.post("/api/agents", json={"display_name": "Auto", "email": "Auto.User@a.test"}, headers=CSRF)
    assert r.status_code == 200, r.text
    ext = r.json()["extension"]
    assert ext.isdigit() and int(ext) >= 1001 and r.json()["email"] == "auto.user@a.test"
    assert sql("SELECT ha1 IS NOT NULL FROM pbx_extension WHERE extension_id=%s", (r.json()["extension_id"],))[0][0] is True
    assert c.post("/api/agents", json={"email": "auto.user@a.test"}, headers=CSRF).status_code == 409   # one per mailbox
    assert c.post("/api/agents", json={"email": "someone@b.test"}, headers=CSRF).status_code == 400     # other domain
    assert c.post("/api/agents", json={"email": "not-an-email"}, headers=CSRF).status_code == 400
    eid = r.json()["extension_id"]
    assert c.put("/api/agents", json={"extension_id": eid, "email": "renamed@a.test"}, headers=CSRF).status_code == 200
    assert c.get("/api/agents?email=renamed@a.test").json()[0]["extension"] == ext
    assert c.put("/api/agents", json={"extension_id": eid, "email": ""}, headers=CSRF).status_code == 200
    assert sql("SELECT email FROM pbx_extension WHERE extension_id=%s", (eid,))[0][0] is None


def test_ensure_creates_once_and_returns_the_digest(ids):
    c = TestClient(app, base_url="https://testserver")
    r1 = c.post("/api/agents/ensure", headers=SERVICE, json={"email": "New.Mailbox@b.test", "display_name": "New Mailbox"})
    assert r1.status_code == 200, r1.text
    j = r1.json()
    assert j["created"] is True and j["sip_domain"] == "b.test" and len(j["ha1"]) == 32
    row = sql("SELECT tenant_id, email, ha1, webrtc_allowed, display_name FROM pbx_extension WHERE extension_id=%s", (j["extension_id"],))[0]
    assert row == (ids["b"]["tid"], "new.mailbox@b.test", j["ha1"], True, "New Mailbox")
    r2 = c.post("/api/agents/ensure", headers=SERVICE, json={"email": "new.mailbox@b.test"}).json()
    assert r2["created"] is False and r2["extension"] == j["extension"] and r2["ha1"] == j["ha1"]
    assert c.post("/api/agents/ensure", headers=SERVICE, json={"email": "x@unknown.test"}).status_code == 404


def test_ensure_links_an_earlier_webmail_extension(ids):
    eid = sql("INSERT INTO pbx_extension (tenant_id, extension, sip_domain, realm, ha1, enabled, webrtc_allowed) "
              "VALUES (%s,'1999','b.test','b.test','0123456789abcdef0123456789abcdef',TRUE,TRUE) RETURNING extension_id", (ids["b"]["tid"],))[0][0]
    c = TestClient(app, base_url="https://testserver")
    r = c.post("/api/agents/ensure", headers=SERVICE, json={"email": "early@b.test", "extension_id_hint": eid}).json()
    assert r["created"] is False and r["extension"] == "1999" and r["ha1"] == "0123456789abcdef0123456789abcdef"
    # a hint pointing into another tenant is not taken
    r2 = c.post("/api/agents/ensure", headers=SERVICE, json={"email": "other@a.test", "extension_id_hint": eid}).json()
    assert r2["created"] is True and r2["extension"] != "1999"


def test_mailbox_removal_and_service_only_endpoints(ids):
    c = TestClient(app, base_url="https://testserver")
    c.post("/api/agents/ensure", headers=SERVICE, json={"email": "leaving@a.test"})
    a = client("admin@a.test")
    owner = client("owner@platform.test")
    for who in (a, owner):
        assert who.post("/api/agents/ensure", json={"email": "x@a.test"}, headers=CSRF).status_code == 403
        assert who.delete("/api/agents/by-email?email=leaving@a.test", headers=CSRF).status_code == 403
    assert c.delete("/api/agents/by-email?email=leaving@a.test", headers=SERVICE).status_code == 200
    assert c.delete("/api/agents/by-email?email=leaving@a.test", headers=SERVICE).status_code == 404
    assert sql("SELECT COUNT(*) FROM pbx_extension WHERE email='leaving@a.test'")[0][0] == 0
