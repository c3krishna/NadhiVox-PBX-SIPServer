"""Sign-in, sessions, roles and tenant scoping for the PBX admin.

Roles
  super_admin   platform owner: every tenant, tenants and their admins, platform settings
  tenant_admin  exactly one tenant: only that tenant's rows, never another tenant's (reads and writes)
  service       the API token (SIPGW_ADMIN_TOKEN) used by other NadhiVox services, e.g. webmail creating extensions;
                same reach as super_admin, never used by a browser

A browser signs in with email + password (Argon2id) and gets an HttpOnly, Secure, SameSite=Strict session cookie whose
sha256 is stored server side. Changes (POST / PUT / DELETE) from a browser must also carry the X-PBX-Admin header,
which a cross-site form or image cannot send.

Two-step sign-in (TOTP, RFC 6238, 30 s steps, +-1 step): required for platform admins - they set it up before anything
else - and optional for tenant admins. With it on, a new session stays "pending" until the code (or a one-time recovery
code) is entered; 5 wrong codes end the session. A code is accepted only once.
"""
import base64
import hashlib
import hmac
import io
import os
import struct
import secrets
import time
from collections import defaultdict, deque
from dataclasses import dataclass
from typing import Optional

import psycopg2
import psycopg2.extras
from argon2 import PasswordHasher
from argon2.exceptions import InvalidHashError, VerificationError
from fastapi import HTTPException, Request
from urllib.parse import quote

CONN = os.environ.get("SIPGW_DB", "host=127.0.0.1 port=5432 user=sipgw password=sipgwtest dbname=sipgw")
SERVICE_TOKEN = os.environ.get("SIPGW_ADMIN_TOKEN", "")
SESSION_COOKIE = "pbx_admin"
SESSION_HOURS = int(os.environ.get("SIPGW_ADMIN_SESSION_HOURS", "12"))
CSRF_HEADER = "x-pbx-admin"
MAX_FAILED = 8            # wrong passwords before the account locks
LOCK_MINUTES = 15
IP_WINDOW = 300           # sign-in attempts per address: IP_LIMIT per IP_WINDOW seconds
IP_LIMIT = 20
MIN_PASSWORD = 12
MFA_MAX_FAILURES = 5
MFA_ISSUER = os.environ.get("SIPGW_MFA_ISSUER", "NadhiVox PBX")
RECOVERY_CODES = 10

_hasher = PasswordHasher()
_ip_attempts = defaultdict(deque)
# a real Argon2id hash to verify against when the email is unknown, so timing does not tell which emails exist
_DUMMY_HASH = _hasher.hash(secrets.token_hex(16))


def db():
    return psycopg2.connect(CONN)


def migrate():
    path = os.path.join(os.path.dirname(__file__), "..", "db", "pbx_admin_auth.sql")
    if not os.path.exists(path):
        path = os.path.join(os.path.dirname(__file__), "pbx_admin_auth.sql")
    with open(path) as f, db() as c, c.cursor() as cur:
        cur.execute(f.read())
        c.commit()


def hash_password(password: str) -> str:
    return _hasher.hash(password)


def check_password_rules(password: str):
    if len(password) < MIN_PASSWORD:
        raise HTTPException(400, f"Use at least {MIN_PASSWORD} characters.")
    if password.lower() == password or password.upper() == password or not any(ch.isdigit() for ch in password):
        raise HTTPException(400, "Use upper- and lower-case letters and at least one digit.")


def new_temporary_password() -> str:
    # readable, meets the rules: e.g. "Kx7m-9QpR-t2Wv"
    alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789"
    while True:
        raw = "".join(secrets.choice(alphabet) for _ in range(12))
        pw = f"{raw[:4]}-{raw[4:8]}-{raw[8:]}"
        if any(c.isdigit() for c in pw) and pw.lower() != pw and pw.upper() != pw:
            return pw


@dataclass
class Principal:
    role: str                      # super_admin | tenant_admin | service
    tenant_id: Optional[int]       # set for tenant_admin only
    user_id: Optional[int] = None
    email: str = "service"
    name: str = ""
    must_change_password: bool = False
    mfa_enabled: bool = False
    mfa_pending: bool = False

    @property
    def is_platform(self) -> bool:
        return self.role in ("super_admin", "service")


def client_ip(request: Request) -> str:
    return (request.client.host if request.client else "") or ""


def _token_hash(token: str) -> str:
    return hashlib.sha256(token.encode()).hexdigest()


def current_principal(request: Request) -> Optional[Principal]:
    authz = request.headers.get("authorization", "")
    if authz.lower().startswith("bearer "):
        got = authz[7:].strip()
        if SERVICE_TOKEN and len(SERVICE_TOKEN) >= 32 and hmac.compare_digest(got, SERVICE_TOKEN):
            return Principal(role="service", tenant_id=None)
        raise HTTPException(403, "forbidden")
    token = request.cookies.get(SESSION_COOKIE)
    if not token:
        return None
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """SELECT u.user_id, u.email, u.name, u.role, u.tenant_id, u.must_change_password, u.totp_enabled,
                      s.mfa_pending
               FROM pbx_admin_session s JOIN pbx_admin_user u ON u.user_id = s.user_id
               LEFT JOIN pbx_tenant t ON t.tenant_id = u.tenant_id
               WHERE s.token_hash = %s AND s.expires_at > now() AND u.enabled
                 AND (u.role = 'super_admin' OR t.enabled)""",
            (_token_hash(token),),
        )
        row = cur.fetchone()
    if not row:
        return None
    return Principal(role=row["role"], tenant_id=row["tenant_id"], user_id=row["user_id"], email=row["email"],
                     name=row["name"], must_change_password=row["must_change_password"],
                     mfa_enabled=row["totp_enabled"], mfa_pending=row["mfa_pending"])


def require_user(request: Request) -> Principal:
    """FastAPI dependency: a signed-in admin (or the service token). Browser changes need the CSRF header."""
    p = current_principal(request)
    if p is None:
        raise HTTPException(401, "Sign in to continue.")
    if p.role != "service" and request.method not in ("GET", "HEAD", "OPTIONS"):
        if request.headers.get(CSRF_HEADER) != "1":
            raise HTTPException(403, "This request was blocked.")
    path = request.url.path
    if p.mfa_pending:
        # until the code is entered, only the code step itself (the other checks come after it)
        if path not in ("/api/auth/me", "/api/auth/logout", "/api/auth/mfa/verify"):
            raise HTTPException(403, "Enter the code from your authenticator app.")
        return p
    if p.must_change_password and path not in ("/api/auth/me", "/api/auth/password", "/api/auth/logout"):
        raise HTTPException(403, "Choose a new password first.")
    if (p.role == "super_admin" and not p.mfa_enabled
            and path not in ("/api/auth/me", "/api/auth/logout", "/api/auth/password", "/api/auth/mfa/setup", "/api/auth/mfa/enable")):
        raise HTTPException(403, "Set up two-step sign-in first.")
    return p


def require_platform(request: Request) -> Principal:
    p = require_user(request)
    if not p.is_platform:
        raise HTTPException(403, "Only the platform owner can do this.")
    return p


# ---- tenant scoping --------------------------------------------------------------------------------------------------

def scope_tenant(p: Principal, requested: Optional[int]) -> Optional[int]:
    """Tenant filter for a list: a tenant admin always gets their own tenant (asking for another one is refused);
    the platform gets what it asked for (None = all tenants)."""
    if p.is_platform:
        return requested or None
    if requested and requested != p.tenant_id:
        raise HTTPException(403, "That tenant is not yours.")
    return p.tenant_id


def tenant_for_write(p: Principal, cur, requested: Optional[int]) -> dict:
    """The tenant row a create / update applies to. Tenant admins can only write to their own tenant."""
    tid = p.tenant_id if not p.is_platform else requested
    if not p.is_platform and requested and requested != p.tenant_id:
        raise HTTPException(403, "That tenant is not yours.")
    if not tid:
        raise HTTPException(400, "Choose a tenant.")
    cur.execute("SELECT tenant_id, tenant_name, sip_domain, max_agents, max_trunks, enabled FROM pbx_tenant WHERE tenant_id=%s", (tid,))
    t = cur.fetchone()
    if not t:
        raise HTTPException(404, "tenant not found")
    return dict(t)


def owned_row(p: Principal, cur, sql: str, row_id) -> dict:
    """Fetch one row whose first column is its tenant_id; a row of another tenant answers 404, like a missing one,
    so a tenant admin cannot even learn that it exists."""
    cur.execute(sql, (row_id,))
    row = cur.fetchone()
    if not row or (not p.is_platform and row["tenant_id"] != p.tenant_id):
        raise HTTPException(404, "not found")
    return dict(row)


# ---- sign-in / sessions ----------------------------------------------------------------------------------------------

def _ip_allowed(ip: str) -> bool:
    now = time.time()
    q = _ip_attempts[ip]
    while q and now - q[0] > IP_WINDOW:
        q.popleft()
    if len(q) >= IP_LIMIT:
        return False
    q.append(now)
    return True


def login(request: Request, email: str, password: str):
    """Returns (session token, principal). Generic error for unknown email / wrong password / disabled account."""
    ip = client_ip(request)
    if not _ip_allowed(ip):
        raise HTTPException(429, "Too many sign-in attempts. Wait a few minutes and try again.")
    email = email.strip().lower()
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """SELECT u.*, (u.locked_until IS NOT NULL AND u.locked_until > now()) AS locked,
                      COALESCE(t.enabled, TRUE) AS tenant_enabled
               FROM pbx_admin_user u LEFT JOIN pbx_tenant t ON t.tenant_id = u.tenant_id
               WHERE lower(u.email) = %s""",
            (email,),
        )
        u = cur.fetchone()
        ok = False
        try:
            ok = _hasher.verify(u["password_hash"] if u else _DUMMY_HASH, password) and bool(u)
        except (VerificationError, InvalidHashError):
            ok = False
        if u and u["locked"]:
            audit(cur, Principal(role=u["role"], tenant_id=u["tenant_id"], user_id=u["user_id"], email=u["email"]),
                  "auth.login", email, ip, result="locked", tenant_id=u["tenant_id"])
            c.commit()
            raise HTTPException(423, f"Too many wrong passwords. Try again in {LOCK_MINUTES} minutes.")
        if not ok or not u["enabled"] or not u["tenant_enabled"]:
            if u:
                cur.execute(
                    """UPDATE pbx_admin_user SET failed_logins = failed_logins + 1,
                         locked_until = CASE WHEN failed_logins + 1 >= %s THEN now() + make_interval(mins => %s)
                                             ELSE locked_until END
                       WHERE user_id = %s""",
                    (MAX_FAILED, LOCK_MINUTES, u["user_id"]),
                )
                audit(cur, Principal(role=u["role"], tenant_id=u["tenant_id"], user_id=u["user_id"], email=u["email"]),
                      "auth.login", email, ip, result="failed", tenant_id=u["tenant_id"])
                c.commit()
            raise HTTPException(401, "Wrong email or password.")
        if _hasher.check_needs_rehash(u["password_hash"]):
            cur.execute("UPDATE pbx_admin_user SET password_hash=%s WHERE user_id=%s", (_hasher.hash(password), u["user_id"]))
        token = secrets.token_urlsafe(32)
        cur.execute(
            """INSERT INTO pbx_admin_session (token_hash, user_id, expires_at, ip, user_agent, mfa_pending)
               VALUES (%s, %s, now() + make_interval(hours => %s), %s, %s, %s)""",
            (_token_hash(token), u["user_id"], SESSION_HOURS, ip, (request.headers.get("user-agent") or "")[:255],
             bool(u["totp_enabled"])),
        )
        cur.execute("UPDATE pbx_admin_user SET failed_logins=0, locked_until=NULL, last_login_at=now() WHERE user_id=%s",
                    (u["user_id"],))
        cur.execute("DELETE FROM pbx_admin_session WHERE expires_at < now()")
        p = Principal(role=u["role"], tenant_id=u["tenant_id"], user_id=u["user_id"], email=u["email"], name=u["name"],
                      must_change_password=u["must_change_password"], mfa_enabled=u["totp_enabled"],
                      mfa_pending=bool(u["totp_enabled"]))
        audit(cur, p, "auth.login", email, ip, result="password-ok" if u["totp_enabled"] else "ok", tenant_id=u["tenant_id"])
        c.commit()
    _ip_attempts.pop(ip, None)
    return token, p


def logout(request: Request):
    token = request.cookies.get(SESSION_COOKIE)
    if token:
        with db() as c, c.cursor() as cur:
            cur.execute("DELETE FROM pbx_admin_session WHERE token_hash=%s", (_token_hash(token),))
            c.commit()


def change_password(p: Principal, current: str, new: str, request: Request):
    if p.user_id is None:
        raise HTTPException(400, "not a signed-in user")
    check_password_rules(new)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute("SELECT password_hash FROM pbx_admin_user WHERE user_id=%s", (p.user_id,))
        row = cur.fetchone()
        try:
            _hasher.verify(row["password_hash"], current)
        except (VerificationError, InvalidHashError):
            raise HTTPException(400, "The current password is not right.")
        if current == new:
            raise HTTPException(400, "Choose a password you have not used here.")
        cur.execute("UPDATE pbx_admin_user SET password_hash=%s, must_change_password=FALSE WHERE user_id=%s",
                    (_hasher.hash(new), p.user_id))
        # sign out every other session of this account
        token = request.cookies.get(SESSION_COOKIE) or ""
        cur.execute("DELETE FROM pbx_admin_session WHERE user_id=%s AND token_hash <> %s", (p.user_id, _token_hash(token)))
        audit(cur, p, "auth.password", p.email, client_ip(request), tenant_id=p.tenant_id)
        c.commit()


def audit(cur, p: Principal, action: str, target: str, ip: str = "", result: str = "ok", tenant_id: Optional[int] = None):
    cur.execute(
        """INSERT INTO pbx_admin_audit (user_id, actor, role, tenant_id, action, target, result, ip)
           VALUES (%s,%s,%s,%s,%s,%s,%s,%s)""",
        (p.user_id, p.email, p.role, tenant_id if tenant_id is not None else p.tenant_id, action, str(target)[:255], result, ip),
    )


# ---- two-step sign-in (TOTP) -----------------------------------------------------------------------------------------

def totp_code(secret_b32: str, step: int) -> str:
    key = base64.b32decode(secret_b32 + "=" * (-len(secret_b32) % 8), casefold=True)
    digest = hmac.new(key, struct.pack(">Q", step), hashlib.sha1).digest()
    offset = digest[-1] & 0x0F
    return f"{(struct.unpack('>I', digest[offset:offset + 4])[0] & 0x7FFFFFFF) % 1000000:06d}"


def _totp_match(secret: str, code: str, last_step: int) -> Optional[int]:
    """The time step the code belongs to (now +- 1 step), never one already used."""
    code = "".join(ch for ch in code if ch.isdigit())
    if len(code) != 6 or not secret:
        return None
    now = int(time.time() // 30)
    for step in (now - 1, now, now + 1):
        if step > last_step and hmac.compare_digest(totp_code(secret, step), code):
            return step
    return None


def _recovery_hash(code: str) -> str:
    return hashlib.sha256("".join(ch for ch in code.lower() if ch.isalnum()).encode()).hexdigest()


def _new_recovery_codes():
    alphabet = "abcdefghjkmnpqrstuvwxyz23456789"
    codes = ["-".join("".join(secrets.choice(alphabet) for _ in range(4)) for _ in range(2)) for _ in range(RECOVERY_CODES)]
    return codes, [_recovery_hash(c) for c in codes]


def mfa_setup(p: Principal) -> dict:
    """A new secret (not active until a code from it is confirmed) and its QR code."""
    import segno
    if p.user_id is None:
        raise HTTPException(400, "not a signed-in user")
    if p.mfa_enabled:
        raise HTTPException(400, "Two-step sign-in is already on.")
    secret = base64.b32encode(secrets.token_bytes(20)).decode().rstrip("=")
    with db() as c, c.cursor() as cur:
        cur.execute("UPDATE pbx_admin_user SET totp_secret=%s WHERE user_id=%s AND NOT totp_enabled", (secret, p.user_id))
        c.commit()
    uri = (f"otpauth://totp/{quote(MFA_ISSUER)}:{quote(p.email)}?secret={secret}&issuer={quote(MFA_ISSUER)}"
           "&algorithm=SHA1&digits=6&period=30")
    buf = io.BytesIO()
    segno.make(uri, error="m").save(buf, kind="svg", scale=5, border=2, xmldecl=False, svgns=True, dark="#0f1535", light="#ffffff")
    qr = "data:image/svg+xml;base64," + base64.b64encode(buf.getvalue()).decode()
    return {"secret": " ".join(secret[i:i + 4] for i in range(0, len(secret), 4)), "otpauth_uri": uri, "qr": qr}


def mfa_enable(p: Principal, code: str, request: Request) -> list:
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute("SELECT totp_secret, totp_enabled, totp_last_step FROM pbx_admin_user WHERE user_id=%s", (p.user_id,))
        u = cur.fetchone()
        if not u or u["totp_enabled"]:
            raise HTTPException(400, "Two-step sign-in is already on.")
        if not u["totp_secret"]:
            raise HTTPException(400, "Start the set-up again.")
        step = _totp_match(u["totp_secret"], code, u["totp_last_step"])
        if step is None:
            raise HTTPException(400, "That code is not right. Check the time on your phone and try the next code.")
        codes, hashes = _new_recovery_codes()
        cur.execute("UPDATE pbx_admin_user SET totp_enabled=TRUE, totp_last_step=%s, recovery_hashes=%s WHERE user_id=%s",
                    (step, hashes, p.user_id))
        audit(cur, p, "auth.mfa_enable", p.email, client_ip(request), tenant_id=p.tenant_id)
        c.commit()
    return codes


def mfa_verify(request: Request, code: str) -> Principal:
    """Second step of a sign-in: an authenticator code or an unused recovery code."""
    th = _token_hash(request.cookies.get(SESSION_COOKIE) or "")
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """SELECT s.mfa_pending, s.mfa_failures, u.user_id, u.email, u.role, u.tenant_id, u.totp_secret,
                      u.totp_last_step, u.recovery_hashes
               FROM pbx_admin_session s JOIN pbx_admin_user u ON u.user_id = s.user_id
               WHERE s.token_hash=%s AND s.expires_at > now() AND u.enabled""", (th,))
        s = cur.fetchone()
        if not s:
            raise HTTPException(401, "Sign in to continue.")
        p = Principal(role=s["role"], tenant_id=s["tenant_id"], user_id=s["user_id"], email=s["email"])
        if not s["mfa_pending"]:
            return p
        ip = client_ip(request)
        step = _totp_match(s["totp_secret"] or "", code, s["totp_last_step"])
        used_recovery = None
        if step is None and any(ch.isalpha() for ch in code):
            h = _recovery_hash(code)
            if h in (s["recovery_hashes"] or []):
                used_recovery = h
        if step is None and used_recovery is None:
            if s["mfa_failures"] + 1 >= MFA_MAX_FAILURES:
                cur.execute("DELETE FROM pbx_admin_session WHERE token_hash=%s", (th,))
                audit(cur, p, "auth.mfa", p.email, ip, result="signed-out", tenant_id=p.tenant_id)
                c.commit()
                raise HTTPException(401, "Too many wrong codes. Sign in again.")
            cur.execute("UPDATE pbx_admin_session SET mfa_failures = mfa_failures + 1 WHERE token_hash=%s", (th,))
            audit(cur, p, "auth.mfa", p.email, ip, result="failed", tenant_id=p.tenant_id)
            c.commit()
            raise HTTPException(400, "That code is not right.")
        if step is not None:
            cur.execute("UPDATE pbx_admin_user SET totp_last_step=%s WHERE user_id=%s", (step, p.user_id))
        else:
            cur.execute("UPDATE pbx_admin_user SET recovery_hashes = array_remove(recovery_hashes, %s) WHERE user_id=%s",
                        (used_recovery, p.user_id))
        cur.execute("UPDATE pbx_admin_session SET mfa_pending=FALSE, mfa_failures=0 WHERE token_hash=%s", (th,))
        audit(cur, p, "auth.mfa", p.email, ip, result="recovery-code" if used_recovery else "ok", tenant_id=p.tenant_id)
        c.commit()
    return p


def mfa_disable(p: Principal, password: str, request: Request):
    if p.role == "super_admin":
        raise HTTPException(400, "Platform admins must keep two-step sign-in on.")
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute("SELECT password_hash FROM pbx_admin_user WHERE user_id=%s", (p.user_id,))
        row = cur.fetchone()
        try:
            _hasher.verify(row["password_hash"], password)
        except (VerificationError, InvalidHashError):
            raise HTTPException(400, "The password is not right.")
        cur.execute("UPDATE pbx_admin_user SET totp_enabled=FALSE, totp_secret=NULL, recovery_hashes='{}' WHERE user_id=%s",
                    (p.user_id,))
        audit(cur, p, "auth.mfa_disable", p.email, client_ip(request), tenant_id=p.tenant_id)
        c.commit()


def mfa_reset(cur, user_id: int):
    """Turn two-step sign-in off for an account (lost phone); its sessions end. Platform admins set it up again at
    their next sign-in."""
    cur.execute("""UPDATE pbx_admin_user SET totp_enabled=FALSE, totp_secret=NULL, recovery_hashes='{}', totp_last_step=0
                   WHERE user_id=%s""", (user_id,))
    cur.execute("DELETE FROM pbx_admin_session WHERE user_id=%s", (user_id,))
