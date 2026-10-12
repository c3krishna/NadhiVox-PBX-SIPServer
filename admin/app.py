#!/usr/bin/env python3
"""NadhiVox PBX admin API + console: tenants, admins, extensions, DIDs, SIP trunks, IVR, voicebots, voicemail, CDR.

Sign-in required (admin/auth.py). The platform owner (super_admin) sees every tenant; a tenant admin sees and changes
only their own tenant - every list is filtered and every row changed by id is checked against the caller's tenant on
the server. Other NadhiVox services (webmail creating extensions) use the API token SIPGW_ADMIN_TOKEN.

Writes PostgreSQL; sipgw_app picks changes up within pbx_refresh_seconds.
Run: uvicorn admin.app:app --host 0.0.0.0 --port 8080
Env: SIPGW_DB (libpq conninfo), SIPGW_ADMIN_TOKEN (service API token, >= 32 chars)
"""
import hashlib
import os
import re
import secrets
from contextlib import asynccontextmanager
from typing import List, Optional

import psycopg2
import psycopg2.errors
import psycopg2.extras
from fastapi import Depends, FastAPI, HTTPException, Request, Response
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

from admin import auth
from admin.auth import Principal, audit, client_ip, db, owned_row, require_platform, require_user, scope_tenant, tenant_for_write

STATIC = os.path.join(os.path.dirname(__file__), "static")
DEST_TYPES = ("extension", "application", "provider", "voicemail", "voicebot", "ivr", "queue")
EXTENSION_RE = re.compile(r"^[0-9]{2,8}$")
FEATURE_CODES = [("*78", "dnd_on"), ("*79", "dnd_off"), ("*72", "cfu"), ("*73", "cfu_off"), ("*90", "cfb"),
                 ("*91", "cfb_off"), ("*92", "cfna"), ("*93", "cfna_off"), ("*70", "rec_on"), ("*71", "rec_off")]

@asynccontextmanager
async def lifespan(_app):
    auth.migrate()
    yield


app = FastAPI(title="NadhiVox PBX Admin", docs_url=None, redoc_url=None, openapi_url=None, lifespan=lifespan)
app.mount("/assets", StaticFiles(directory=STATIC), name="assets")


@app.middleware("http")
async def _headers(request: Request, call_next):
    response = await call_next(request)
    response.headers["X-Content-Type-Options"] = "nosniff"
    response.headers["Referrer-Policy"] = "no-referrer"
    response.headers["X-Frame-Options"] = "DENY"
    response.headers["Content-Security-Policy"] = (
        "default-src 'self'; img-src 'self' data:; style-src 'self' 'unsafe-inline'; script-src 'self'; "
        "connect-src 'self' wss:; frame-ancestors 'none'; base-uri 'none'; form-action 'self'")
    if request.url.path.startswith("/api/"):
        response.headers["Cache-Control"] = "no-store"
    return response


def cur_of(c):
    return c.cursor(cursor_factory=psycopg2.extras.RealDictCursor)


def ha1(user, realm, password):
    return hashlib.md5(f"{user}:{realm}:{password}".encode()).hexdigest()


def rows(cur):
    return [dict(r) for r in cur.fetchall()]


def where_tenant(tid: Optional[int], col: str = "tenant_id"):
    return (f" WHERE {col}=%s", [tid]) if tid else ("", [])


# ---- pages -----------------------------------------------------------------------------------------------------------

@app.get("/")
def index():
    return FileResponse(os.path.join(STATIC, "index.html"))


@app.get("/api/health")
def health():
    return {"ok": True}


@app.get("/api/phone-config")
def phone_config(p: Principal = Depends(require_user)):
    host = os.environ.get("SIPGW_PUBLIC_HOST", "")
    return {
        "ws_url": os.environ.get("SIPGW_WSS_URL", "wss://%s:8089" % host),
        "sip_domain": os.environ.get("SIPGW_SIP_DOMAIN", ""),
        "stun": os.environ.get("SIPGW_STUN", "stun:stun.l.google.com:19302"),
    }


# ---- sign-in ---------------------------------------------------------------------------------------------------------

class LoginIn(BaseModel):
    email: str = Field(max_length=255)
    password: str = Field(max_length=256)


def me_payload(p: Principal):
    tenant = None
    if p.tenant_id:
        with db() as c, cur_of(c) as cur:
            cur.execute("SELECT tenant_id, tenant_name, sip_domain FROM pbx_tenant WHERE tenant_id=%s", (p.tenant_id,))
            tenant = cur.fetchone()
    return {"user": {"email": p.email, "name": p.name, "role": p.role, "tenant": dict(tenant) if tenant else None,
                     "must_change_password": p.must_change_password, "mfa_enabled": p.mfa_enabled,
                     "mfa_pending": p.mfa_pending, "mfa_setup_required": p.role == "super_admin" and not p.mfa_enabled}}


@app.post("/api/auth/login")
def login(body: LoginIn, request: Request, response: Response):
    token, p = auth.login(request, body.email, body.password)
    secure = request.url.scheme == "https" or request.headers.get("x-forwarded-proto") == "https"
    response.set_cookie(auth.SESSION_COOKIE, token, max_age=auth.SESSION_HOURS * 3600, httponly=True, secure=secure,
                        samesite="strict", path="/")
    return me_payload(p)


@app.post("/api/auth/logout")
def logout(request: Request, response: Response):
    auth.logout(request)
    response.delete_cookie(auth.SESSION_COOKIE, path="/")
    return {"ok": True}


@app.get("/api/auth/me")
def me(request: Request):
    p = auth.current_principal(request)
    if p is None or p.role == "service":
        raise HTTPException(401, "Sign in to continue.")
    return me_payload(p)


class PasswordIn(BaseModel):
    current: str = Field(max_length=256)
    new: str = Field(max_length=256)


@app.post("/api/auth/password")
def password(body: PasswordIn, request: Request, p: Principal = Depends(require_user)):
    auth.change_password(p, body.current, body.new, request)
    return {"ok": True}


class CodeIn(BaseModel):
    code: str = Field(max_length=32)


class DisableMfaIn(BaseModel):
    password: str = Field(max_length=256)


@app.post("/api/auth/mfa/setup")
def mfa_setup(p: Principal = Depends(require_user)):
    return auth.mfa_setup(p)


@app.post("/api/auth/mfa/enable")
def mfa_enable(body: CodeIn, request: Request, p: Principal = Depends(require_user)):
    # recovery codes are shown once, here
    return {"recovery_codes": auth.mfa_enable(p, body.code, request)}


@app.post("/api/auth/mfa/verify")
def mfa_verify(body: CodeIn, request: Request, p: Principal = Depends(require_user)):
    auth.mfa_verify(request, body.code)
    return me_payload(auth.current_principal(request))


@app.post("/api/auth/mfa/disable")
def mfa_disable(body: DisableMfaIn, request: Request, p: Principal = Depends(require_user)):
    auth.mfa_disable(p, body.password, request)
    return {"ok": True}


# ---- admins ----------------------------------------------------------------------------------------------------------

class UserIn(BaseModel):
    email: str = Field(max_length=255)
    name: str = Field(default="", max_length=128)
    role: str = "tenant_admin"
    tenant_id: Optional[int] = None


class UserPut(BaseModel):
    user_id: int
    name: Optional[str] = Field(default=None, max_length=128)
    enabled: Optional[bool] = None


class UserRef(BaseModel):
    user_id: int


def _owned_user(p: Principal, cur, user_id: int) -> dict:
    cur.execute("SELECT tenant_id, user_id, email, role FROM pbx_admin_user WHERE user_id=%s", (user_id,))
    u = cur.fetchone()
    if not u or (not p.is_platform and u["tenant_id"] != p.tenant_id):
        raise HTTPException(404, "not found")
    return dict(u)


@app.get("/api/users")
def list_users(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    with db() as c, cur_of(c) as cur:
        sql = """SELECT u.user_id, u.email, u.name, u.role, u.tenant_id, t.tenant_name, u.enabled, u.must_change_password,
                        u.last_login_at, u.created_at, u.totp_enabled AS mfa_enabled,
                        (u.locked_until IS NOT NULL AND u.locked_until > now()) AS locked
                 FROM pbx_admin_user u LEFT JOIN pbx_tenant t ON t.tenant_id = u.tenant_id"""
        if tid:
            cur.execute(sql + " WHERE u.tenant_id=%s ORDER BY u.email", (tid,))
        else:
            cur.execute(sql + " ORDER BY u.role DESC, t.tenant_name NULLS FIRST, u.email")
        return rows(cur)


@app.post("/api/users")
def create_user(body: UserIn, request: Request, p: Principal = Depends(require_user)):
    email = body.email.strip().lower()
    if not re.match(r"^[^@\s]+@[^@\s]+\.[^@\s]+$", email):
        raise HTTPException(400, "Enter a valid email address.")
    if body.role not in ("super_admin", "tenant_admin"):
        raise HTTPException(400, "bad role")
    if body.role == "super_admin" and not p.is_platform:
        raise HTTPException(403, "Only the platform owner can add platform admins.")
    temp = auth.new_temporary_password()
    with db() as c, cur_of(c) as cur:
        tid = None
        if body.role == "tenant_admin":
            tid = tenant_for_write(p, cur, body.tenant_id)["tenant_id"]
        try:
            cur.execute(
                """INSERT INTO pbx_admin_user (email, name, role, tenant_id, password_hash, must_change_password)
                   VALUES (%s,%s,%s,%s,%s,TRUE) RETURNING user_id""",
                (email, body.name.strip(), body.role, tid, auth.hash_password(temp)))
        except psycopg2.errors.UniqueViolation:
            raise HTTPException(409, "An admin with this email already exists.")
        uid = cur.fetchone()["user_id"]
        audit(cur, p, "user.create", f"{email} ({body.role})", client_ip(request), tenant_id=tid)
        c.commit()
    # shown once to whoever created the account; it must be changed at first sign-in
    return {"user_id": uid, "email": email, "temporary_password": temp}


@app.put("/api/users")
def put_user(body: UserPut, request: Request, p: Principal = Depends(require_user)):
    with db() as c, cur_of(c) as cur:
        u = _owned_user(p, cur, body.user_id)
        if body.enabled is False and u["user_id"] == p.user_id:
            raise HTTPException(400, "You cannot disable your own account.")
        if body.name is not None:
            cur.execute("UPDATE pbx_admin_user SET name=%s WHERE user_id=%s", (body.name.strip(), u["user_id"]))
        if body.enabled is not None:
            cur.execute("UPDATE pbx_admin_user SET enabled=%s WHERE user_id=%s", (body.enabled, u["user_id"]))
            if not body.enabled:
                cur.execute("DELETE FROM pbx_admin_session WHERE user_id=%s", (u["user_id"],))
        audit(cur, p, "user.update", u["email"], client_ip(request), tenant_id=u["tenant_id"])
        c.commit()
    return {"ok": True}


@app.post("/api/users/reset")
def reset_user(body: UserRef, request: Request, p: Principal = Depends(require_user)):
    temp = auth.new_temporary_password()
    with db() as c, cur_of(c) as cur:
        u = _owned_user(p, cur, body.user_id)
        cur.execute("""UPDATE pbx_admin_user SET password_hash=%s, must_change_password=TRUE, failed_logins=0,
                       locked_until=NULL WHERE user_id=%s""", (auth.hash_password(temp), u["user_id"]))
        cur.execute("DELETE FROM pbx_admin_session WHERE user_id=%s", (u["user_id"],))
        audit(cur, p, "user.reset_password", u["email"], client_ip(request), tenant_id=u["tenant_id"])
        c.commit()
    return {"email": u["email"], "temporary_password": temp}


@app.post("/api/users/reset-mfa")
def reset_user_mfa(body: UserRef, request: Request, p: Principal = Depends(require_user)):
    """Lost phone: turn another admin's two-step sign-in off (platform admins set it up again at their next sign-in)."""
    if not p.is_platform:
        raise HTTPException(403, "Ask the platform owner to reset two-step sign-in.")
    with db() as c, cur_of(c) as cur:
        u = _owned_user(p, cur, body.user_id)
        if u["user_id"] == p.user_id:
            raise HTTPException(400, "You cannot reset your own two-step sign-in here.")
        auth.mfa_reset(cur, u["user_id"])
        audit(cur, p, "user.reset_mfa", u["email"], client_ip(request), tenant_id=u["tenant_id"])
        c.commit()
    return {"ok": True}


@app.delete("/api/users")
def delete_user(user_id: int, request: Request, p: Principal = Depends(require_user)):
    with db() as c, cur_of(c) as cur:
        u = _owned_user(p, cur, user_id)
        if u["user_id"] == p.user_id:
            raise HTTPException(400, "You cannot delete your own account.")
        if u["role"] == "super_admin":
            cur.execute("SELECT COUNT(*) AS n FROM pbx_admin_user WHERE role='super_admin' AND enabled")
            if cur.fetchone()["n"] <= 1:
                raise HTTPException(400, "Keep at least one platform admin.")
        cur.execute("DELETE FROM pbx_admin_user WHERE user_id=%s", (u["user_id"],))
        audit(cur, p, "user.delete", u["email"], client_ip(request), tenant_id=u["tenant_id"])
        c.commit()
    return {"ok": True}


# ---- tenants ---------------------------------------------------------------------------------------------------------

class TenantIn(BaseModel):
    tenant_name: str = Field(max_length=64)
    sip_domain: str = Field(max_length=128)
    max_agents: int = 50
    max_trunks: int = 5
    enabled: bool = True


class TenantPut(BaseModel):
    tenant_id: int
    tenant_name: Optional[str] = Field(default=None, max_length=64)
    max_agents: Optional[int] = None
    max_trunks: Optional[int] = None
    enabled: Optional[bool] = None


@app.get("/api/tenants")
def list_tenants(p: Principal = Depends(require_user)):
    with db() as c, cur_of(c) as cur:
        sql = """SELECT t.*, (SELECT COUNT(*) FROM pbx_extension e WHERE e.tenant_id = t.tenant_id) AS extensions,
                        (SELECT COUNT(*) FROM pbx_did d WHERE d.tenant_id = t.tenant_id) AS dids,
                        (SELECT COUNT(*) FROM pbx_sip_trunk k WHERE k.tenant_id = t.tenant_id) AS trunks
                 FROM pbx_tenant t"""
        if p.is_platform:
            cur.execute(sql + " ORDER BY t.tenant_name")
        else:
            cur.execute(sql + " WHERE t.tenant_id=%s", (p.tenant_id,))
        return rows(cur)


@app.post("/api/tenants")
def create_tenant(body: TenantIn, request: Request, p: Principal = Depends(require_platform)):
    domain = body.sip_domain.strip().lower()
    if not re.match(r"^[a-z0-9]([a-z0-9-]*[a-z0-9])?(\.[a-z0-9]([a-z0-9-]*[a-z0-9])?)+$", domain):
        raise HTTPException(400, "Enter a SIP domain such as example.com.")
    trunks = min(max(body.max_trunks, 1), 5)
    with db() as c, cur_of(c) as cur:
        cur.execute("SELECT 1 FROM pbx_tenant WHERE lower(sip_domain)=%s", (domain,))
        if cur.fetchone():
            raise HTTPException(409, "Another tenant already uses this SIP domain.")
        try:
            cur.execute(
                "INSERT INTO pbx_tenant (tenant_name, sip_domain, max_agents, max_trunks, enabled) "
                "VALUES (%s,%s,%s,%s,%s) RETURNING *",
                (body.tenant_name.strip(), domain, max(body.max_agents, 1), trunks, body.enabled))
        except psycopg2.errors.UniqueViolation:
            raise HTTPException(409, "A tenant with this name already exists.")
        row = dict(cur.fetchone())
        for code, action in FEATURE_CODES:
            cur.execute("""INSERT INTO pbx_feature_code (tenant_id, code, action, enabled) VALUES (%s,%s,%s,TRUE)
                           ON CONFLICT (tenant_id, code) DO NOTHING""", (row["tenant_id"], code, action))
        audit(cur, p, "tenant.create", f"{row['tenant_name']} ({domain})", client_ip(request), tenant_id=row["tenant_id"])
        c.commit()
        return row


@app.put("/api/tenants")
def put_tenant(body: TenantPut, request: Request, p: Principal = Depends(require_platform)):
    with db() as c, cur_of(c) as cur:
        cur.execute("SELECT * FROM pbx_tenant WHERE tenant_id=%s", (body.tenant_id,))
        t = cur.fetchone()
        if not t:
            raise HTTPException(404, "tenant not found")
        cur.execute(
            "UPDATE pbx_tenant SET tenant_name=%s, max_agents=%s, max_trunks=%s, enabled=%s WHERE tenant_id=%s RETURNING *",
            ((body.tenant_name or t["tenant_name"]).strip(), max(body.max_agents or t["max_agents"], 1),
             min(max(body.max_trunks or t["max_trunks"], 1), 5),
             t["enabled"] if body.enabled is None else body.enabled, body.tenant_id))
        row = dict(cur.fetchone())
        if body.enabled is False:
            cur.execute("DELETE FROM pbx_admin_session WHERE user_id IN (SELECT user_id FROM pbx_admin_user WHERE tenant_id=%s)",
                        (body.tenant_id,))
        audit(cur, p, "tenant.update", row["tenant_name"], client_ip(request), tenant_id=body.tenant_id)
        c.commit()
        return row


# ---- overview --------------------------------------------------------------------------------------------------------

@app.get("/api/overview")
def overview(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    with db() as c, cur_of(c) as cur:
        def count(sql, args=()):
            cur.execute(sql, args)
            return cur.fetchone()["n"]
        w, a = where_tenant(tid)
        out = {
            "extensions": count("SELECT COUNT(*) AS n FROM pbx_extension" + w, a),
            "dids": count("SELECT COUNT(*) AS n FROM pbx_did" + w, a),
            "trunks": count("SELECT COUNT(*) AS n FROM pbx_sip_trunk" + w, a),
            "ivr_menus": count("SELECT COUNT(*) AS n FROM pbx_ivr_menu" + w, a),
            "calls_today": count("SELECT COUNT(*) AS n FROM pbx_cdr WHERE started_at >= date_trunc('day', now())"
                                 + (" AND tenant_id=%s" if tid else ""), a),
            "tenants": count("SELECT COUNT(*) AS n FROM pbx_tenant") if p.is_platform and not tid else 1,
        }
        domains = _domains(cur, tid)
        out["registered"] = count(
            "SELECT COUNT(DISTINCT aor) AS n FROM pbx_binding WHERE expires_at > now()"
            + (" AND split_part(aor, '@', 2) = ANY(%s)" if domains is not None else ""),
            (domains,) if domains is not None else ())
        return out


def _domains(cur, tid: Optional[int]):
    """SIP domains of a tenant (registrations are keyed by user@domain); None = no filter."""
    if not tid:
        return None
    cur.execute("SELECT lower(sip_domain) AS d FROM pbx_tenant WHERE tenant_id=%s", (tid,))
    return [r["d"] for r in cur.fetchall()]


# ---- extensions ------------------------------------------------------------------------------------------------------

class AgentIn(BaseModel):
    tenant_id: Optional[int] = None
    extension: str = ""            # empty: the next free number from FIRST_EXTENSION
    email: str = ""                # the mailbox this extension belongs to (optional, unique per tenant)
    sip_domain: str = ""           # ignored: an extension always lives on its tenant's SIP domain
    password: str = ""
    display_name: str = Field(default="", max_length=120)
    webrtc_allowed: bool = False
    outbound_cli: str = ""
    call_limit: int = 2
    dnd: bool = False
    cf_unconditional: str = ""
    cf_busy: str = ""
    cf_no_answer: str = ""
    cf_unreachable: str = ""
    vm_enabled: bool = False
    record_calls: bool = False
    agent_label: str = ""


FIRST_EXTENSION = int(os.environ.get("SIPGW_FIRST_EXTENSION", "1001"))
EMAIL_RE = re.compile(r"^[^@\s]+@[^@\s]+\.[^@\s]+$")


def _next_extension(cur, tenant_id: int) -> str:
    cur.execute("SELECT extension FROM pbx_extension WHERE tenant_id=%s", (tenant_id,))
    used = {r["extension"] for r in cur.fetchall()}
    n = FIRST_EXTENSION
    while str(n) in used:
        n += 1
    return str(n)


def _clean_email(email: str) -> Optional[str]:
    email = (email or "").strip().lower()
    if not email:
        return None
    if not EMAIL_RE.match(email):
        raise HTTPException(400, "Enter a valid email address.")
    return email


def _email_free(cur, tenant_id: int, email: Optional[str], extension_id: Optional[int] = None):
    if not email:
        return
    cur.execute("SELECT extension FROM pbx_extension WHERE tenant_id=%s AND lower(email)=%s"
                + (" AND extension_id <> %s" if extension_id else ""),
                (tenant_id, email, extension_id) if extension_id else (tenant_id, email))
    row = cur.fetchone()
    if row:
        raise HTTPException(409, f"{email} already has extension {row['extension']}.")


def _insert_extension(cur, t: dict, ext: str, email: Optional[str], body: "AgentIn", password: str) -> dict:
    domain = t["sip_domain"]
    cur.execute(
        """INSERT INTO pbx_extension
           (tenant_id, extension, email, sip_domain, display_name, realm, ha1, password,
            webrtc_allowed, outbound_cli, call_limit, dnd, cf_unconditional, cf_busy,
            cf_no_answer, cf_unreachable, vm_enabled, record_calls, agent_label)
           VALUES (%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s)
           RETURNING extension_id, extension, email, sip_domain, ha1""",
        (t["tenant_id"], ext, email, domain, body.display_name.strip(), domain,
         ha1(ext, domain, password) if password else None, password or None,
         body.webrtc_allowed, body.outbound_cli, body.call_limit, body.dnd, body.cf_unconditional, body.cf_busy,
         body.cf_no_answer, body.cf_unreachable, body.vm_enabled, body.record_calls, body.agent_label))
    return dict(cur.fetchone())


@app.get("/api/agents")
def list_agents(tenant_id: Optional[int] = None, email: Optional[str] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid, "e.tenant_id")
    if email:
        w += (" AND " if w else " WHERE ") + "lower(e.email) = %s"
        a = a + [email.strip().lower()]
    with db() as c, cur_of(c) as cur:
        cur.execute(
            """SELECT e.extension_id, e.tenant_id, t.tenant_name, e.extension, e.email, e.sip_domain, e.display_name,
                      e.webrtc_allowed, e.outbound_cli, e.call_limit, e.dnd, e.cf_unconditional, e.cf_busy,
                      e.cf_no_answer, e.cf_unreachable, e.vm_enabled, e.record_calls, e.agent_label, e.enabled,
                      EXISTS (SELECT 1 FROM pbx_binding b WHERE b.aor = e.extension || '@' || e.sip_domain
                              AND b.expires_at > now()) AS online
               FROM pbx_extension e JOIN pbx_tenant t ON t.tenant_id = e.tenant_id""" + w
            + " ORDER BY t.tenant_name, length(e.extension), e.extension", a)
        return rows(cur)


@app.post("/api/agents")
def create_agent(body: AgentIn, request: Request, p: Principal = Depends(require_user)):
    ext = body.extension.strip()
    if ext and not EXTENSION_RE.match(ext):
        raise HTTPException(400, "An extension is 2 to 8 digits.")
    email = _clean_email(body.email)
    with db() as c, cur_of(c) as cur:
        t = tenant_for_write(p, cur, body.tenant_id)
        if email and email.split("@")[1] != t["sip_domain"].lower():
            raise HTTPException(400, f"Use a {t['sip_domain']} email address for this tenant.")
        cur.execute("SELECT COUNT(*) AS n FROM pbx_extension WHERE tenant_id=%s", (t["tenant_id"],))
        if cur.fetchone()["n"] >= t["max_agents"]:
            raise HTTPException(400, "This tenant has reached its extension limit.")
        ext = ext or _next_extension(cur, t["tenant_id"])
        cur.execute("SELECT 1 FROM pbx_extension WHERE tenant_id=%s AND extension=%s", (t["tenant_id"], ext))
        if cur.fetchone():
            raise HTTPException(409, f"Extension {ext} already exists.")
        _email_free(cur, t["tenant_id"], email)
        # a browser (webmail) extension always gets a random SIP password, so it has a digest to register with
        password = body.password or (secrets.token_hex(24) if (body.webrtc_allowed or email) else "")
        row = _insert_extension(cur, t, ext, email, body, password)
        audit(cur, p, "extension.create", f"{ext}@{t['sip_domain']}" + (f" ({email})" if email else ""), client_ip(request),
              tenant_id=t["tenant_id"])
        c.commit()
        return {"extension_id": row["extension_id"], "extension": row["extension"], "email": row["email"]}


class AgentPut(BaseModel):
    extension_id: int
    display_name: Optional[str] = Field(default=None, max_length=120)
    email: Optional[str] = None
    dnd: bool = False
    record_calls: bool = False
    cf_unconditional: str = ""
    cf_busy: str = ""
    cf_no_answer: str = ""
    cf_unreachable: str = ""
    password: str = ""
    webrtc_allowed: Optional[bool] = None
    outbound_cli: Optional[str] = None
    call_limit: Optional[int] = None
    vm_enabled: Optional[bool] = None
    enabled: Optional[bool] = None


@app.put("/api/agents")
def put_agent(body: AgentPut, request: Request, p: Principal = Depends(require_user)):
    with db() as c, cur_of(c) as cur:
        e = owned_row(p, cur, "SELECT tenant_id, extension, sip_domain FROM pbx_extension WHERE extension_id=%s", body.extension_id)
        cur.execute(
            """UPDATE pbx_extension SET dnd=%s, record_calls=%s, cf_unconditional=%s, cf_busy=%s, cf_no_answer=%s,
               cf_unreachable=%s WHERE extension_id=%s""",
            (body.dnd, body.record_calls, body.cf_unconditional.strip(), body.cf_busy.strip(), body.cf_no_answer.strip(),
             body.cf_unreachable.strip(), body.extension_id))
        if body.email is not None:
            email = _clean_email(body.email)
            if email and email.split("@")[1] != e["sip_domain"].lower():
                raise HTTPException(400, f"Use a {e['sip_domain']} email address for this extension.")
            _email_free(cur, e["tenant_id"], email, body.extension_id)
            cur.execute("UPDATE pbx_extension SET email=%s WHERE extension_id=%s", (email, body.extension_id))
        if body.password:
            cur.execute("UPDATE pbx_extension SET password=%s, ha1=%s WHERE extension_id=%s",
                        (body.password, ha1(e["extension"], e["sip_domain"], body.password), body.extension_id))
        for col in ("display_name", "webrtc_allowed", "outbound_cli", "call_limit", "vm_enabled", "enabled"):
            val = getattr(body, col)
            if val is not None:
                cur.execute(f"UPDATE pbx_extension SET {col}=%s WHERE extension_id=%s",
                            (val.strip() if isinstance(val, str) else val, body.extension_id))
        audit(cur, p, "extension.update", f"{e['extension']}@{e['sip_domain']}", client_ip(request), tenant_id=e["tenant_id"])
        c.commit()
    return {"ok": True, "extension_id": body.extension_id}


@app.delete("/api/agents")
def delete_agent(extension_id: int, request: Request, p: Principal = Depends(require_user)):
    with db() as c, cur_of(c) as cur:
        e = owned_row(p, cur, "SELECT tenant_id, extension, sip_domain FROM pbx_extension WHERE extension_id=%s", extension_id)
        cur.execute("DELETE FROM pbx_extension WHERE extension_id=%s", (extension_id,))
        audit(cur, p, "extension.delete", f"{e['extension']}@{e['sip_domain']}", client_ip(request), tenant_id=e["tenant_id"])
        c.commit()
    return {"ok": True, "extension_id": extension_id}


# ---- mailbox <-> extension (service token only: the mail platform and webmail) ---------------------------------------

def require_service(request: Request) -> Principal:
    p = require_user(request)
    if p.role != "service":
        raise HTTPException(403, "For NadhiVox services only.")
    return p


class EnsureIn(BaseModel):
    email: str = Field(max_length=255)
    display_name: str = Field(default="", max_length=120)
    extension_id_hint: Optional[int] = None    # webmail's earlier extension for this mailbox (before emails were stored)


def _tenant_of_email(cur, email: str) -> dict:
    domain = email.split("@")[1]
    cur.execute("SELECT tenant_id, tenant_name, sip_domain, max_agents, max_trunks, enabled FROM pbx_tenant "
                "WHERE lower(sip_domain)=%s", (domain,))
    t = cur.fetchone()
    if not t or not t["enabled"]:
        raise HTTPException(404, f"The PBX has no tenant for {domain}.")
    return dict(t)


@app.post("/api/agents/ensure")
def ensure_agent(body: EnsureIn, request: Request, p: Principal = Depends(require_service)):
    """The mailbox's extension - created (next free number, browser sign-in allowed, random SIP password) when it has
    none. Returns the digest HA1 the browser registers with. Called when a mailbox is created and at webmail sign-in."""
    email = _clean_email(body.email)
    if not email:
        raise HTTPException(400, "email required")
    with db() as c, cur_of(c) as cur:
        t = _tenant_of_email(cur, email)
        cur.execute("SELECT extension_id, extension, email, sip_domain, ha1, enabled FROM pbx_extension "
                    "WHERE tenant_id=%s AND lower(email)=%s", (t["tenant_id"], email))
        row = cur.fetchone()
        created = False
        if not row and body.extension_id_hint:
            # an extension webmail made before extensions carried emails: claim it if it is unowned and in this tenant
            cur.execute("UPDATE pbx_extension SET email=%s WHERE extension_id=%s AND tenant_id=%s AND email IS NULL "
                        "RETURNING extension_id, extension, email, sip_domain, ha1, enabled",
                        (email, body.extension_id_hint, t["tenant_id"]))
            row = cur.fetchone()
            if row:
                audit(cur, p, "extension.link", f"{row['extension']}@{t['sip_domain']} ({email})", client_ip(request), tenant_id=t["tenant_id"])
        if not row:
            cur.execute("SELECT COUNT(*) AS n FROM pbx_extension WHERE tenant_id=%s", (t["tenant_id"],))
            if cur.fetchone()["n"] >= t["max_agents"]:
                raise HTTPException(409, "This tenant has reached its extension limit.")
            ext = _next_extension(cur, t["tenant_id"])
            spec = AgentIn(email=email, display_name=body.display_name, webrtc_allowed=True)
            row = _insert_extension(cur, t, ext, email, spec, secrets.token_hex(24))
            row["enabled"] = True
            created = True
            audit(cur, p, "extension.create", f"{ext}@{t['sip_domain']} ({email})", client_ip(request), tenant_id=t["tenant_id"])
        elif not row["ha1"]:
            # made in the admin without a password: give it one so the browser can register
            pw = secrets.token_hex(24)
            cur.execute("UPDATE pbx_extension SET password=%s, ha1=%s, webrtc_allowed=TRUE WHERE extension_id=%s RETURNING ha1",
                        (pw, ha1(row["extension"], row["sip_domain"], pw), row["extension_id"]))
            row = {**row, "ha1": cur.fetchone()["ha1"]}
        c.commit()
    return {"extension_id": row["extension_id"], "extension": row["extension"], "sip_domain": row["sip_domain"],
            "realm": row["sip_domain"], "ha1": row["ha1"], "enabled": row["enabled"], "created": created}


@app.delete("/api/agents/by-email")
def delete_agent_by_email(email: str, request: Request, p: Principal = Depends(require_service)):
    """A mailbox was deleted: its extension goes too (calls and records stay)."""
    email = _clean_email(email)
    with db() as c, cur_of(c) as cur:
        t = _tenant_of_email(cur, email)
        cur.execute("DELETE FROM pbx_extension WHERE tenant_id=%s AND lower(email)=%s RETURNING extension",
                    (t["tenant_id"], email))
        row = cur.fetchone()
        if not row:
            raise HTTPException(404, "no extension for that mailbox")
        audit(cur, p, "extension.delete", f"{row['extension']}@{t['sip_domain']} ({email}, mailbox deleted)", client_ip(request),
              tenant_id=t["tenant_id"])
        c.commit()
    return {"ok": True, "extension": row["extension"]}


# ---- DIDs ------------------------------------------------------------------------------------------------------------

class DidIn(BaseModel):
    tenant_id: Optional[int] = None
    did: str = Field(max_length=32)
    destination_type: str
    destination: str = Field(max_length=128)
    match_from: str = ""
    match_to: str = ""
    description: str = ""


class DidPut(DidIn):
    did_id: int
    enabled: bool = True


def _did_free(cur, did: str, tenant_id: int, did_id: Optional[int] = None):
    """A number can belong to one tenant only: inbound calls are routed by it."""
    cur.execute("SELECT tenant_id FROM pbx_did WHERE did=%s AND tenant_id <> %s" + (" AND did_id <> %s" if did_id else ""),
                (did, tenant_id, did_id) if did_id else (did, tenant_id))
    if cur.fetchone():
        raise HTTPException(409, f"{did} is already used by another tenant.")


@app.get("/api/dids")
def list_dids(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid, "d.tenant_id")
    with db() as c, cur_of(c) as cur:
        cur.execute("SELECT d.*, t.tenant_name FROM pbx_did d JOIN pbx_tenant t ON t.tenant_id = d.tenant_id" + w
                    + " ORDER BY t.tenant_name, d.did", a)
        return rows(cur)


@app.post("/api/dids")
def create_did(body: DidIn, request: Request, p: Principal = Depends(require_user)):
    if body.destination_type not in DEST_TYPES:
        raise HTTPException(400, "bad destination_type")
    did = body.did.strip()
    with db() as c, cur_of(c) as cur:
        t = tenant_for_write(p, cur, body.tenant_id)
        _did_free(cur, did, t["tenant_id"])
        try:
            cur.execute(
                """INSERT INTO pbx_did (tenant_id, did, destination_type, destination, match_from, match_to, description)
                   VALUES (%s,%s,%s,%s,%s,%s,%s) RETURNING *""",
                (t["tenant_id"], did, body.destination_type, body.destination.strip(), body.match_from, body.match_to,
                 body.description))
        except psycopg2.errors.UniqueViolation:
            raise HTTPException(409, f"{did} already exists.")
        row = dict(cur.fetchone())
        audit(cur, p, "did.create", did, client_ip(request), tenant_id=t["tenant_id"])
        c.commit()
        return row


@app.put("/api/dids")
def put_did(body: DidPut, request: Request, p: Principal = Depends(require_user)):
    if body.destination_type not in DEST_TYPES:
        raise HTTPException(400, "bad destination_type")
    did = body.did.strip()
    with db() as c, cur_of(c) as cur:
        d = owned_row(p, cur, "SELECT tenant_id, did FROM pbx_did WHERE did_id=%s", body.did_id)
        # moving a number to another tenant is a platform decision
        tid = body.tenant_id if (p.is_platform and body.tenant_id) else d["tenant_id"]
        if p.is_platform and body.tenant_id:
            tenant_for_write(p, cur, tid)
        _did_free(cur, did, tid, body.did_id)
        cur.execute(
            """UPDATE pbx_did SET tenant_id=%s, did=%s, destination_type=%s, destination=%s,
               match_from=%s, match_to=%s, description=%s, enabled=%s
               WHERE did_id=%s RETURNING *""",
            (tid, did, body.destination_type, body.destination.strip(), body.match_from, body.match_to,
             body.description, body.enabled, body.did_id))
        row = dict(cur.fetchone())
        audit(cur, p, "did.update", did, client_ip(request), tenant_id=tid)
        c.commit()
        return row


@app.delete("/api/dids")
def delete_did(did_id: int, request: Request, p: Principal = Depends(require_user)):
    with db() as c, cur_of(c) as cur:
        d = owned_row(p, cur, "SELECT tenant_id, did FROM pbx_did WHERE did_id=%s", did_id)
        cur.execute("DELETE FROM pbx_did WHERE did_id=%s", (did_id,))
        audit(cur, p, "did.delete", d["did"], client_ip(request), tenant_id=d["tenant_id"])
        c.commit()
    return {"ok": True, "did_id": did_id}


class DidBulkIn(BaseModel):
    tenant_id: Optional[int] = None
    csv: str = Field(max_length=200_000)
    default_type: str = "extension"


@app.post("/api/dids/upload")
def upload_dids(body: DidBulkIn, request: Request, p: Principal = Depends(require_user)):
    """CSV lines: did,destination_type,destination[,match_from]  or  did,extension (default_type)."""
    created, updated, errors = 0, 0, []
    with db() as c, cur_of(c) as cur:
        t = tenant_for_write(p, cur, body.tenant_id)
        for raw in body.csv.splitlines():
            line = raw.strip()
            if not line or line.startswith("#") or line.lower().startswith("did"):
                continue
            parts = [x.strip() for x in line.split(",")]
            if len(parts) < 2:
                errors.append(line)
                continue
            did = parts[0]
            if len(parts) == 2:
                dtype, dest, match_from = body.default_type, parts[1], ""
            else:
                dtype, dest = parts[1], parts[2]
                match_from = parts[3] if len(parts) > 3 else ""
            if dtype not in DEST_TYPES:
                errors.append(line)
                continue
            cur.execute("SELECT 1 FROM pbx_did WHERE did=%s AND tenant_id <> %s", (did, t["tenant_id"]))
            if cur.fetchone():
                errors.append(f"{line}  (used by another tenant)")
                continue
            cur.execute(
                """INSERT INTO pbx_did (tenant_id, did, destination_type, destination, match_from)
                   VALUES (%s,%s,%s,%s,%s)
                   ON CONFLICT (tenant_id, did) DO UPDATE
                     SET destination_type = EXCLUDED.destination_type,
                         destination = EXCLUDED.destination,
                         match_from = EXCLUDED.match_from
                   RETURNING (xmax = 0) AS inserted""",
                (t["tenant_id"], did, dtype, dest, match_from))
            if cur.fetchone()["inserted"]:
                created += 1
            else:
                updated += 1
        audit(cur, p, "did.upload", f"{created} new, {updated} updated", client_ip(request), tenant_id=t["tenant_id"])
        c.commit()
    return {"created": created, "updated": updated, "errors": errors}


# ---- SIP trunks ------------------------------------------------------------------------------------------------------

class TrunkIn(BaseModel):
    tenant_id: Optional[int] = None
    name: str = Field(max_length=64)
    sip_proxy_host: str = Field(max_length=255)
    sip_proxy_port: int = 5060
    sip_domain: str = ""
    register_required: bool = True
    auth_username: str = ""
    auth_password: str = ""
    auth_realm: str = ""
    profile: str = "generic"
    codec_prefs: str = "PCMA,PCMU"
    register_dids: str = ""
    pivot_number: str = ""


class TrunkPut(TrunkIn):
    trunk_id: int
    enabled: bool = True


def _trunk_host_free(cur, host: str, tenant_id: int, trunk_id: Optional[int] = None):
    """Inbound calls are matched to a tenant by the provider's address: two tenants cannot share one."""
    cur.execute("SELECT 1 FROM pbx_sip_trunk WHERE lower(sip_proxy_host)=lower(%s) AND tenant_id <> %s"
                + (" AND trunk_id <> %s" if trunk_id else ""), (host, tenant_id, trunk_id) if trunk_id else (host, tenant_id))
    if cur.fetchone():
        raise HTTPException(409, "Another tenant already has a trunk to this provider address.")


@app.get("/api/trunks")
def list_trunks(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid, "k.tenant_id")
    with db() as c, cur_of(c) as cur:
        cur.execute(
            """SELECT k.trunk_id, k.tenant_id, t.tenant_name, k.name, k.sip_proxy_host, k.sip_proxy_port, k.sip_domain,
                      k.register_required, k.auth_username, k.profile, k.codec_prefs, k.register_dids, k.pivot_number,
                      k.enabled, (k.auth_password <> '') AS has_secret
               FROM pbx_sip_trunk k JOIN pbx_tenant t ON t.tenant_id = k.tenant_id""" + w + " ORDER BY t.tenant_name, k.name", a)
        return rows(cur)


@app.post("/api/trunks")
def create_trunk(body: TrunkIn, request: Request, p: Principal = Depends(require_user)):
    host = body.sip_proxy_host.strip()
    if not host:
        raise HTTPException(400, "Enter the provider's SIP host.")
    with db() as c, cur_of(c) as cur:
        t = tenant_for_write(p, cur, body.tenant_id)
        cur.execute("SELECT COUNT(*) AS n FROM pbx_sip_trunk WHERE tenant_id=%s", (t["tenant_id"],))
        if cur.fetchone()["n"] >= max(int(t["max_trunks"] or 5), 1):
            raise HTTPException(400, "This tenant has reached its SIP trunk limit.")
        _trunk_host_free(cur, host, t["tenant_id"])
        cur.execute(
            """INSERT INTO pbx_sip_trunk
               (tenant_id, name, sip_proxy_host, sip_proxy_port, sip_domain, register_required,
                auth_username, auth_password, auth_realm, profile, codec_prefs, register_dids, pivot_number)
               VALUES (%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s) RETURNING trunk_id""",
            (t["tenant_id"], body.name.strip(), host, body.sip_proxy_port, body.sip_domain or host, body.register_required,
             body.auth_username, body.auth_password, body.auth_realm or body.sip_domain, body.profile, body.codec_prefs,
             body.register_dids, body.pivot_number))
        row = dict(cur.fetchone())
        audit(cur, p, "trunk.create", f"{body.name} ({host})", client_ip(request), tenant_id=t["tenant_id"])
        c.commit()
        return row


@app.put("/api/trunks")
def put_trunk(body: TrunkPut, request: Request, p: Principal = Depends(require_user)):
    host = body.sip_proxy_host.strip()
    with db() as c, cur_of(c) as cur:
        k = owned_row(p, cur, "SELECT tenant_id, name FROM pbx_sip_trunk WHERE trunk_id=%s", body.trunk_id)
        _trunk_host_free(cur, host, k["tenant_id"], body.trunk_id)
        cur.execute(
            """UPDATE pbx_sip_trunk SET name=%s, sip_proxy_host=%s, sip_proxy_port=%s,
               sip_domain=%s, register_required=%s, auth_username=%s,
               auth_realm=%s, profile=%s, codec_prefs=%s, register_dids=%s,
               pivot_number=%s, enabled=%s
               WHERE trunk_id=%s RETURNING trunk_id, name""",
            (body.name.strip(), host, body.sip_proxy_port, body.sip_domain or host, body.register_required,
             body.auth_username, body.auth_realm or body.sip_domain, body.profile, body.codec_prefs, body.register_dids,
             body.pivot_number, body.enabled, body.trunk_id))
        row = dict(cur.fetchone())
        if body.auth_password:
            cur.execute("UPDATE pbx_sip_trunk SET auth_password=%s WHERE trunk_id=%s", (body.auth_password, body.trunk_id))
        audit(cur, p, "trunk.update", body.name, client_ip(request), tenant_id=k["tenant_id"])
        c.commit()
        return row


@app.delete("/api/trunks")
def delete_trunk(trunk_id: int, request: Request, p: Principal = Depends(require_user)):
    with db() as c, cur_of(c) as cur:
        k = owned_row(p, cur, "SELECT tenant_id, name FROM pbx_sip_trunk WHERE trunk_id=%s", trunk_id)
        cur.execute("DELETE FROM pbx_sip_trunk WHERE trunk_id=%s", (trunk_id,))
        audit(cur, p, "trunk.delete", k["name"], client_ip(request), tenant_id=k["tenant_id"])
        c.commit()
    return {"ok": True, "trunk_id": trunk_id}


# ---- platform settings (super admin) ---------------------------------------------------------------------------------

class SettingsIn(BaseModel):
    sip_log_enabled: bool = True
    sip_debug: bool = False
    rtp_record_dir: str = "/var/lib/sipgw/recordings"
    smtp_host: Optional[str] = None
    smtp_port: Optional[int] = None
    smtp_user: Optional[str] = None
    smtp_pass: Optional[str] = None
    smtp_from: Optional[str] = None
    smtp_tls: Optional[bool] = None
    stt_url: Optional[str] = None
    llm_url: Optional[str] = None
    tts_url: Optional[str] = None
    tts_voice: Optional[str] = None
    llm_model: Optional[str] = None
    webhook_url: Optional[str] = None
    webhook_secret: Optional[str] = None


@app.get("/api/settings")
def get_settings(p: Principal = Depends(require_platform)):
    with db() as c, cur_of(c) as cur:
        try:
            cur.execute(
                "SELECT sip_log_enabled, sip_debug, rtp_record_dir, media_dir, "
                "smtp_host, smtp_port, smtp_user, smtp_from, smtp_tls, stt_url, llm_url, "
                "tts_url, tts_voice, llm_model, "
                "webhook_url, (webhook_secret <> '') AS webhook_secret_set "
                "FROM pbx_gateway_settings WHERE settings_id=1")
        except Exception:
            c.rollback()
            cur.execute("SELECT sip_log_enabled, sip_debug, rtp_record_dir, media_dir FROM pbx_gateway_settings WHERE settings_id=1")
        row = cur.fetchone()
        return dict(row) if row else {}


@app.put("/api/settings")
def put_settings(body: SettingsIn, request: Request, p: Principal = Depends(require_platform)):
    with db() as c, cur_of(c) as cur:
        cur.execute("UPDATE pbx_gateway_settings SET sip_log_enabled=%s, sip_debug=%s, rtp_record_dir=%s WHERE settings_id=1",
                    (body.sip_log_enabled, body.sip_debug, body.rtp_record_dir))
        for col in ("smtp_host", "smtp_port", "smtp_user", "smtp_from", "smtp_tls", "stt_url", "llm_url", "tts_url",
                    "tts_voice", "llm_model", "webhook_url"):
            val = getattr(body, col)
            if val is not None:
                cur.execute(f"UPDATE pbx_gateway_settings SET {col}=%s WHERE settings_id=1", (val,))
        if body.smtp_pass:
            cur.execute("UPDATE pbx_gateway_settings SET smtp_pass=%s WHERE settings_id=1", (body.smtp_pass,))
        if body.webhook_secret:
            cur.execute("UPDATE pbx_gateway_settings SET webhook_secret=%s WHERE settings_id=1", (body.webhook_secret,))
        audit(cur, p, "settings.update", "platform", client_ip(request), tenant_id=None)
        c.commit()
    return {"ok": True}


# ---- voicebots / IVR -------------------------------------------------------------------------------------------------

class BotIn(BaseModel):
    tenant_id: Optional[int] = None
    name: str = Field(max_length=64)
    stt_url: str = ""
    tts_url: str = ""
    match_from: str = ""
    match_to: str = ""


@app.get("/api/voicebots")
def list_bots(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid, "b.tenant_id")
    with db() as c, cur_of(c) as cur:
        cur.execute("SELECT b.*, t.tenant_name FROM pbx_voicebot b JOIN pbx_tenant t ON t.tenant_id = b.tenant_id" + w
                    + " ORDER BY t.tenant_name, b.name", a)
        return rows(cur)


@app.post("/api/voicebots")
def create_bot(body: BotIn, request: Request, p: Principal = Depends(require_user)):
    with db() as c, cur_of(c) as cur:
        t = tenant_for_write(p, cur, body.tenant_id)
        # the speech services are fetched by the PBX's own workers: only the platform may point them somewhere
        stt = body.stt_url if p.is_platform else ""
        tts = body.tts_url if p.is_platform else ""
        cur.execute(
            """INSERT INTO pbx_voicebot (tenant_id, name, stt_url, tts_url, match_from, match_to)
               VALUES (%s,%s,%s,%s,%s,%s) RETURNING *""",
            (t["tenant_id"], body.name.strip(), stt, tts, body.match_from, body.match_to))
        row = dict(cur.fetchone())
        audit(cur, p, "voicebot.create", body.name, client_ip(request), tenant_id=t["tenant_id"])
        c.commit()
        return row


class IvrOptionIn(BaseModel):
    digit: str
    dest_type: str = "extension"
    dest: str


class IvrIn(BaseModel):
    tenant_id: Optional[int] = None
    name: str = Field(max_length=64)
    timeout_seconds: int = 12
    timeout_dest_type: str = "voicemail"
    timeout_dest: str = ""
    prompt_text: str = Field(default="", max_length=2000)
    options: List[IvrOptionIn] = Field(default_factory=list)


@app.get("/api/ivr")
def list_ivr(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid, "m.tenant_id")
    with db() as c, cur_of(c) as cur:
        cur.execute(
            """SELECT m.menu_id, m.tenant_id, t.tenant_name, m.name, m.timeout_seconds,
                      m.timeout_dest_type, m.timeout_dest, m.enabled,
                      COALESCE(m.prompt_text,'') AS prompt_text,
                      COALESCE(m.prompt_path,'') AS prompt_path,
                      o.digit, o.dest_type, o.destination
               FROM pbx_ivr_menu m JOIN pbx_tenant t ON t.tenant_id = m.tenant_id
               LEFT JOIN pbx_ivr_option o ON o.menu_id = m.menu_id""" + w + " ORDER BY t.tenant_name, m.name, o.digit", a)
        return rows(cur)


@app.post("/api/ivr")
def create_ivr(body: IvrIn, request: Request, p: Principal = Depends(require_user)):
    with db() as c, cur_of(c) as cur:
        t = tenant_for_write(p, cur, body.tenant_id)
        cur.execute(
            """INSERT INTO pbx_ivr_menu (tenant_id, name, timeout_seconds, timeout_dest_type, timeout_dest, prompt_text)
               VALUES (%s,%s,%s,%s,%s,%s) RETURNING *""",
            (t["tenant_id"], body.name.strip(), body.timeout_seconds, body.timeout_dest_type, body.timeout_dest,
             body.prompt_text or ""))
        menu = dict(cur.fetchone())
        for opt in body.options:
            d = (opt.digit or "")[:1]
            if d:
                cur.execute("INSERT INTO pbx_ivr_option (menu_id, digit, dest_type, destination) VALUES (%s,%s,%s,%s)",
                            (menu["menu_id"], d, opt.dest_type, opt.dest))
        audit(cur, p, "ivr.create", body.name, client_ip(request), tenant_id=t["tenant_id"])
        c.commit()
        return menu


# ---- calls, recordings, registrations, queues, voicemail, webhooks, audit ---------------------------------------------

def _limit(n: int) -> int:
    return min(max(n, 1), 200)


@app.get("/api/cdr")
def list_cdr(limit: int = 50, tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid)
    with db() as c, cur_of(c) as cur:
        cur.execute("SELECT cdr_id, tenant_id, call_id, caller, callee, started_at, ended_at, duration_sec, disposition "
                    "FROM pbx_cdr" + w + " ORDER BY started_at DESC LIMIT %s", a + [_limit(limit)])
        return rows(cur)


@app.get("/api/recordings")
def list_recordings(limit: int = 50, tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid)
    with db() as c, cur_of(c) as cur:
        cur.execute("SELECT recording_id, tenant_id, call_id, caller, callee, audio_path, duration_sec, created_at "
                    "FROM pbx_recording" + w + " ORDER BY created_at DESC LIMIT %s", a + [_limit(limit)])
        return rows(cur)


@app.get("/api/bindings")
def list_bindings(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    with db() as c, cur_of(c) as cur:
        domains = _domains(cur, tid)
        sql = ("SELECT aor, transport, source_ip, source_port, user_agent, expires_at FROM pbx_binding "
               "WHERE expires_at > now()")
        if domains is not None:
            cur.execute(sql + " AND lower(split_part(aor, '@', 2)) = ANY(%s) ORDER BY aor", (domains,))
        else:
            cur.execute(sql + " ORDER BY aor")
        return rows(cur)


@app.get("/api/queues")
def list_queues(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid, "q.tenant_id")
    with db() as c, cur_of(c) as cur:
        cur.execute(
            """SELECT q.queue_id, q.tenant_id, q.name, q.timeout_seconds, q.overflow_dest, q.ring_seconds, m.extension
               FROM pbx_queue q LEFT JOIN pbx_queue_member m ON m.queue_id = q.queue_id""" + w
            + " ORDER BY q.name, m.extension", a)
        return rows(cur)


@app.get("/api/holidays")
def list_holidays(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid)
    with db() as c, cur_of(c) as cur:
        cur.execute("SELECT holiday_id, tenant_id, holiday_date, name FROM pbx_holiday" + w + " ORDER BY holiday_date", a)
        return rows(cur)


@app.get("/api/mailboxes")
def list_mailboxes(tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid)
    with db() as c, cur_of(c) as cur:
        cur.execute("SELECT box_id, tenant_id, mailbox, email, (pin_hash <> '') AS has_pin FROM pbx_voicemail_box" + w
                    + " ORDER BY mailbox", a)
        return rows(cur)


class MailboxIn(BaseModel):
    box_id: int
    email: str = ""
    pin: str = ""


@app.put("/api/mailboxes")
def put_mailbox(body: MailboxIn, request: Request, p: Principal = Depends(require_user)):
    if body.pin and not re.match(r"^[0-9]{4,10}$", body.pin.strip()):
        raise HTTPException(400, "A PIN is 4 to 10 digits.")
    with db() as c, cur_of(c) as cur:
        b = owned_row(p, cur, "SELECT tenant_id, mailbox FROM pbx_voicemail_box WHERE box_id=%s", body.box_id)
        if body.pin:
            cur.execute("UPDATE pbx_voicemail_box SET email=%s, pin_hash=%s WHERE box_id=%s",
                        (body.email.strip(), body.pin.strip(), body.box_id))
        else:
            cur.execute("UPDATE pbx_voicemail_box SET email=%s WHERE box_id=%s", (body.email.strip(), body.box_id))
        audit(cur, p, "mailbox.update", b["mailbox"], client_ip(request), tenant_id=b["tenant_id"])
        c.commit()
    return {"ok": True, "box_id": body.box_id}


@app.get("/api/voicemail")
def list_voicemail(limit: int = 30, tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid, "b.tenant_id")
    with db() as c, cur_of(c) as cur:
        cur.execute(
            """SELECT m.message_id, b.tenant_id, b.mailbox, m.caller, m.duration_sec, m.transcript,
                      m.summary, m.email_sent, m.created_at
               FROM pbx_voicemail_message m JOIN pbx_voicemail_box b ON b.box_id = m.box_id""" + w
            + " ORDER BY m.created_at DESC LIMIT %s", a + [_limit(limit)])
        return rows(cur)


@app.get("/api/webhooks")
def list_webhooks(limit: int = 40, tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid)
    with db() as c, cur_of(c) as cur:
        cur.execute(
            """SELECT event_id, tenant_id, event_type, call_id, caller, callee, disposition,
                      recording_path, delivered, attempts, last_error, created_at, delivered_at
               FROM pbx_webhook_event""" + w + " ORDER BY event_id DESC LIMIT %s", a + [_limit(limit)])
        return rows(cur)


@app.get("/api/audit")
def list_audit(limit: int = 100, tenant_id: Optional[int] = None, p: Principal = Depends(require_user)):
    tid = scope_tenant(p, tenant_id)
    w, a = where_tenant(tid)
    with db() as c, cur_of(c) as cur:
        cur.execute("SELECT at, actor, role, tenant_id, action, target, result, ip FROM pbx_admin_audit" + w
                    + " ORDER BY at DESC LIMIT %s", a + [_limit(limit)])
        return rows(cur)
