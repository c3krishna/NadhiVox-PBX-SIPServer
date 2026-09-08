#!/usr/bin/env python3
"""SIPGW PBX admin: tenants, agents, DIDs, SIP trunks (max 5), CF, SIP log.
Writes PostgreSQL; sipgw_app picks changes up on pbx_refresh_seconds.
Run: uvicorn admin.app:app --host 0.0.0.0 --port 8080
Env: SIPGW_DB (libpq conninfo), SIPGW_ADMIN_TOKEN
"""
import hashlib
import os
from typing import Optional, List

import psycopg2
import psycopg2.extras
from fastapi import FastAPI, Header, HTTPException
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

CONN = os.environ.get(
    "SIPGW_DB",
    "host=127.0.0.1 port=5432 user=sipgw password=sipgwtest dbname=sipgw",
)
TOKEN = os.environ.get("SIPGW_ADMIN_TOKEN", "changeme")
STATIC = os.path.join(os.path.dirname(__file__), "static")

app = FastAPI(title="SIPGW PBX Admin")
app.mount("/assets", StaticFiles(directory=STATIC), name="assets")


def db():
    return psycopg2.connect(CONN)


def auth(authorization: Optional[str]):
    if not authorization:
        raise HTTPException(401, "missing Authorization")
    got = authorization.replace("Bearer ", "").strip()
    if got != TOKEN:
        raise HTTPException(403, "forbidden")


def ha1(user, realm, password):
    return hashlib.md5(f"{user}:{realm}:{password}".encode()).hexdigest()


@app.get("/")
def index():
    return FileResponse(os.path.join(STATIC, "index.html"))


@app.get("/phone")
def phone_page():
    return FileResponse(os.path.join(STATIC, "phone.html"))


@app.get("/api/phone-config")
def phone_config():
    host = os.environ.get("SIPGW_PUBLIC_HOST", "192.168.13.196")
    return {
        "ws_url": os.environ.get("SIPGW_WSS_URL", "wss://%s:8089" % host),
        "sip_domain": os.environ.get("SIPGW_SIP_DOMAIN", "worktual.tech"),
        "stun": os.environ.get("SIPGW_STUN", "stun:stun.l.google.com:19302"),
    }


@app.get("/api/health")
def health():
    return {"ok": True}


class TenantIn(BaseModel):
    tenant_name: str
    sip_domain: str
    max_agents: int = 50
    max_trunks: int = 5
    enabled: bool = True


@app.get("/api/tenants")
def list_tenants(authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute("SELECT * FROM pbx_tenant ORDER BY tenant_id")
        return list(cur.fetchall())


@app.post("/api/tenants")
def create_tenant(body: TenantIn, authorization: Optional[str] = Header(None)):
    auth(authorization)
    trunks = min(max(body.max_trunks, 1), 5)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            "INSERT INTO pbx_tenant (tenant_name, sip_domain, max_agents, max_trunks, enabled) "
            "VALUES (%s,%s,%s,%s,%s) RETURNING *",
            (body.tenant_name, body.sip_domain, body.max_agents, trunks, body.enabled),
        )
        row = cur.fetchone()
        c.commit()
        return dict(row)


class AgentIn(BaseModel):
    tenant_id: int
    extension: str
    sip_domain: str
    password: str = ""
    display_name: str = ""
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


@app.get("/api/agents")
def list_agents(tenant_id: Optional[int] = None, authorization: Optional[str] = Header(None)):
    auth(authorization)
    q = "SELECT extension_id, tenant_id, extension, sip_domain, display_name, webrtc_allowed, outbound_cli, call_limit, dnd, cf_unconditional, cf_busy, cf_no_answer, cf_unreachable, vm_enabled, record_calls, agent_label, enabled FROM pbx_extension"
    args = []
    if tenant_id:
        q += " WHERE tenant_id = %s"
        args.append(tenant_id)
    q += " ORDER BY extension"
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(q, args)
        return list(cur.fetchall())


@app.post("/api/agents")
def create_agent(body: AgentIn, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute("SELECT max_agents FROM pbx_tenant WHERE tenant_id=%s", (body.tenant_id,))
        t = cur.fetchone()
        if not t:
            raise HTTPException(404, "tenant not found")
        cur.execute("SELECT COUNT(*) AS n FROM pbx_extension WHERE tenant_id=%s", (body.tenant_id,))
        if cur.fetchone()["n"] >= t["max_agents"]:
            raise HTTPException(400, "max_agents reached")
        digest = ha1(body.extension, body.sip_domain, body.password) if body.password else None
        cur.execute(
            """INSERT INTO pbx_extension
               (tenant_id, extension, sip_domain, display_name, realm, ha1, password,
                webrtc_allowed, outbound_cli, call_limit, dnd, cf_unconditional, cf_busy,
                cf_no_answer, cf_unreachable, vm_enabled, record_calls, agent_label)
               VALUES (%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s)
               RETURNING extension_id""",
            (body.tenant_id, body.extension, body.sip_domain, body.display_name,
             body.sip_domain, digest, body.password or None, body.webrtc_allowed, body.outbound_cli,
             body.call_limit, body.dnd, body.cf_unconditional, body.cf_busy,
             body.cf_no_answer, body.cf_unreachable, body.vm_enabled,
             body.record_calls, body.agent_label),
        )
        row = cur.fetchone()
        c.commit()
        return dict(row)


class AgentFwdIn(BaseModel):
    extension_id: int
    dnd: bool = False
    record_calls: bool = False
    cf_unconditional: str = ""
    cf_busy: str = ""
    cf_no_answer: str = ""
    cf_unreachable: str = ""
    password: str = ""
    webrtc_allowed: Optional[bool] = None
    outbound_cli: Optional[str] = None
    enabled: Optional[bool] = None


@app.put("/api/agents")
def put_agent(body: AgentFwdIn, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            "UPDATE pbx_extension SET dnd=%s, record_calls=%s, "
            "cf_unconditional=%s, cf_busy=%s, cf_no_answer=%s, cf_unreachable=%s "
            "WHERE extension_id=%s RETURNING extension_id, extension, sip_domain, dnd, "
            "record_calls, cf_unconditional, cf_busy, cf_no_answer, cf_unreachable",
            (body.dnd, body.record_calls, body.cf_unconditional.strip(),
             body.cf_busy.strip(), body.cf_no_answer.strip(),
             body.cf_unreachable.strip(), body.extension_id),
        )
        row = cur.fetchone()
        if not row:
            raise HTTPException(404, "agent not found")
        if body.password:
            digest = ha1(row["extension"], row["sip_domain"], body.password)
            cur.execute(
                "UPDATE pbx_extension SET password=%s, ha1=%s WHERE extension_id=%s",
                (body.password, digest, body.extension_id),
            )
        if body.webrtc_allowed is not None:
            cur.execute("UPDATE pbx_extension SET webrtc_allowed=%s WHERE extension_id=%s",
                        (body.webrtc_allowed, body.extension_id))
        if body.outbound_cli is not None:
            cur.execute("UPDATE pbx_extension SET outbound_cli=%s WHERE extension_id=%s",
                        (body.outbound_cli, body.extension_id))
        if body.enabled is not None:
            cur.execute("UPDATE pbx_extension SET enabled=%s WHERE extension_id=%s",
                        (body.enabled, body.extension_id))
        c.commit()
        return dict(row)


@app.delete("/api/agents")
def delete_agent(extension_id: int, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor() as cur:
        cur.execute("DELETE FROM pbx_extension WHERE extension_id=%s", (extension_id,))
        if cur.rowcount < 1:
            raise HTTPException(404, "agent not found")
        c.commit()
    return {"ok": True, "extension_id": extension_id}


class DidIn(BaseModel):
    tenant_id: int
    did: str
    destination_type: str
    destination: str
    match_from: str = ""
    match_to: str = ""
    description: str = ""


@app.get("/api/dids")
def list_dids(tenant_id: Optional[int] = None, authorization: Optional[str] = Header(None)):
    auth(authorization)
    q = "SELECT * FROM pbx_did"
    args = []
    if tenant_id:
        q += " WHERE tenant_id=%s"
        args.append(tenant_id)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(q, args)
        return list(cur.fetchall())


@app.post("/api/dids")
def create_did(body: DidIn, authorization: Optional[str] = Header(None)):
    auth(authorization)
    if body.destination_type not in ("extension", "application", "provider", "voicemail", "voicebot", "ivr", "queue"):
        raise HTTPException(400, "bad destination_type")
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """INSERT INTO pbx_did (tenant_id, did, destination_type, destination, match_from, match_to, description)
               VALUES (%s,%s,%s,%s,%s,%s,%s) RETURNING *""",
            (body.tenant_id, body.did, body.destination_type, body.destination,
             body.match_from, body.match_to, body.description),
        )
        row = cur.fetchone()
        c.commit()
        return dict(row)


class DidPut(DidIn):
    did_id: int
    enabled: bool = True


@app.put("/api/dids")
def put_did(body: DidPut, authorization: Optional[str] = Header(None)):
    auth(authorization)
    if body.destination_type not in ("extension", "application", "provider", "voicemail", "voicebot", "ivr", "queue"):
        raise HTTPException(400, "bad destination_type")
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """UPDATE pbx_did SET tenant_id=%s, did=%s, destination_type=%s, destination=%s,
               match_from=%s, match_to=%s, description=%s, enabled=%s
               WHERE did_id=%s RETURNING *""",
            (body.tenant_id, body.did, body.destination_type, body.destination,
             body.match_from, body.match_to, body.description, body.enabled, body.did_id),
        )
        row = cur.fetchone()
        if not row:
            raise HTTPException(404, "did not found")
        c.commit()
        return dict(row)


@app.delete("/api/dids")
def delete_did(did_id: int, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor() as cur:
        cur.execute("DELETE FROM pbx_did WHERE did_id=%s", (did_id,))
        if cur.rowcount < 1:
            raise HTTPException(404, "did not found")
        c.commit()
    return {"ok": True, "did_id": did_id}


class DidBulkIn(BaseModel):
    tenant_id: int
    csv: str
    default_type: str = "extension"


@app.post("/api/dids/upload")
def upload_dids(body: DidBulkIn, authorization: Optional[str] = Header(None)):
    """CSV lines: did,destination_type,destination[,match_from]
    destination_type may be omitted (uses default_type; destination is then the extension).
    """
    auth(authorization)
    dest_ok = ("extension", "application", "provider", "voicemail", "voicebot", "ivr", "queue")
    created, updated, errors = 0, 0, []
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        for raw in body.csv.splitlines():
            line = raw.strip()
            if not line or line.startswith("#") or line.lower().startswith("did"):
                continue
            parts = [p.strip() for p in line.split(",")]
            if len(parts) < 2:
                errors.append(line)
                continue
            did = parts[0]
            if len(parts) == 2:
                dtype, dest = body.default_type, parts[1]
                match_from = ""
            else:
                dtype, dest = parts[1], parts[2]
                match_from = parts[3] if len(parts) > 3 else ""
            if dtype not in dest_ok:
                errors.append(line)
                continue
            cur.execute(
                """INSERT INTO pbx_did (tenant_id, did, destination_type, destination, match_from)
                   VALUES (%s,%s,%s,%s,%s)
                   ON CONFLICT (tenant_id, did) DO UPDATE
                     SET destination_type = EXCLUDED.destination_type,
                         destination = EXCLUDED.destination,
                         match_from = EXCLUDED.match_from
                   RETURNING (xmax = 0) AS inserted""",
                (body.tenant_id, did, dtype, dest, match_from),
            )
            row = cur.fetchone()
            if row and row.get("inserted"):
                created += 1
            else:
                updated += 1
        c.commit()
    return {"created": created, "updated": updated, "errors": errors}


class TrunkIn(BaseModel):
    tenant_id: int
    name: str
    sip_proxy_host: str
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


@app.get("/api/trunks")
def list_trunks(tenant_id: Optional[int] = None, authorization: Optional[str] = Header(None)):
    auth(authorization)
    q = "SELECT trunk_id, tenant_id, name, sip_proxy_host, sip_proxy_port, sip_domain, register_required, auth_username, profile, codec_prefs, register_dids, enabled FROM pbx_sip_trunk"
    args = []
    if tenant_id:
        q += " WHERE tenant_id=%s"
        args.append(tenant_id)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(q, args)
        return list(cur.fetchall())


@app.post("/api/trunks")
def create_trunk(body: TrunkIn, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute("SELECT max_trunks FROM pbx_tenant WHERE tenant_id=%s", (body.tenant_id,))
        t = cur.fetchone()
        if not t:
            raise HTTPException(404, "tenant not found")
        cap = max(int(t["max_trunks"] or 5), 1)
        cur.execute("SELECT COUNT(*) AS n FROM pbx_sip_trunk WHERE tenant_id=%s", (body.tenant_id,))
        if cur.fetchone()["n"] >= cap:
            raise HTTPException(400, "max SIP trunks for this tenant reached")
        cur.execute(
            """INSERT INTO pbx_sip_trunk
               (tenant_id, name, sip_proxy_host, sip_proxy_port, sip_domain, register_required,
                auth_username, auth_password, auth_realm, profile, codec_prefs, register_dids, pivot_number)
               VALUES (%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s) RETURNING trunk_id""",
            (body.tenant_id, body.name, body.sip_proxy_host, body.sip_proxy_port,
             body.sip_domain or body.sip_proxy_host, body.register_required,
             body.auth_username, body.auth_password, body.auth_realm or body.sip_domain,
             body.profile, body.codec_prefs, body.register_dids, body.pivot_number),
        )
        row = cur.fetchone()
        c.commit()
        return dict(row)


class TrunkPut(TrunkIn):
    trunk_id: int
    enabled: bool = True


@app.put("/api/trunks")
def put_trunk(body: TrunkPut, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """UPDATE pbx_sip_trunk SET name=%s, sip_proxy_host=%s, sip_proxy_port=%s,
               sip_domain=%s, register_required=%s, auth_username=%s,
               auth_realm=%s, profile=%s, codec_prefs=%s, register_dids=%s,
               pivot_number=%s, enabled=%s
               WHERE trunk_id=%s AND tenant_id=%s RETURNING trunk_id, name""",
            (body.name, body.sip_proxy_host, body.sip_proxy_port,
             body.sip_domain or body.sip_proxy_host, body.register_required,
             body.auth_username, body.auth_realm or body.sip_domain,
             body.profile, body.codec_prefs, body.register_dids, body.pivot_number,
             body.enabled, body.trunk_id, body.tenant_id),
        )
        row = cur.fetchone()
        if not row:
            raise HTTPException(404, "trunk not found")
        if body.auth_password:
            cur.execute("UPDATE pbx_sip_trunk SET auth_password=%s WHERE trunk_id=%s",
                        (body.auth_password, body.trunk_id))
        c.commit()
        return dict(row)


@app.delete("/api/trunks")
def delete_trunk(trunk_id: int, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor() as cur:
        cur.execute("DELETE FROM pbx_sip_trunk WHERE trunk_id=%s", (trunk_id,))
        if cur.rowcount < 1:
            raise HTTPException(404, "trunk not found")
        c.commit()
    return {"ok": True, "trunk_id": trunk_id}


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
def get_settings(authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        try:
            cur.execute(
                "SELECT sip_log_enabled, sip_debug, rtp_record_dir, media_dir, "
                "smtp_host, smtp_port, smtp_user, smtp_from, smtp_tls, stt_url, llm_url, "
                "tts_url, tts_voice, llm_model, "
                "webhook_url, (webhook_secret <> '') AS webhook_secret_set "
                "FROM pbx_gateway_settings WHERE settings_id=1"
            )
        except Exception:
            c.rollback()
            cur.execute(
                "SELECT sip_log_enabled, sip_debug, rtp_record_dir, media_dir "
                "FROM pbx_gateway_settings WHERE settings_id=1"
            )
        row = cur.fetchone()
        return dict(row) if row else {}


@app.put("/api/settings")
def put_settings(body: SettingsIn, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor() as cur:
        cur.execute(
            "UPDATE pbx_gateway_settings SET sip_log_enabled=%s, sip_debug=%s, rtp_record_dir=%s WHERE settings_id=1",
            (body.sip_log_enabled, body.sip_debug, body.rtp_record_dir),
        )
        if body.smtp_host is not None:
            cur.execute("UPDATE pbx_gateway_settings SET smtp_host=%s WHERE settings_id=1", (body.smtp_host,))
        if body.smtp_port is not None:
            cur.execute("UPDATE pbx_gateway_settings SET smtp_port=%s WHERE settings_id=1", (body.smtp_port,))
        if body.smtp_user is not None:
            cur.execute("UPDATE pbx_gateway_settings SET smtp_user=%s WHERE settings_id=1", (body.smtp_user,))
        if body.smtp_pass:
            cur.execute("UPDATE pbx_gateway_settings SET smtp_pass=%s WHERE settings_id=1", (body.smtp_pass,))
        if body.smtp_from is not None:
            cur.execute("UPDATE pbx_gateway_settings SET smtp_from=%s WHERE settings_id=1", (body.smtp_from,))
        if body.smtp_tls is not None:
            cur.execute("UPDATE pbx_gateway_settings SET smtp_tls=%s WHERE settings_id=1", (body.smtp_tls,))
        if body.stt_url is not None:
            cur.execute("UPDATE pbx_gateway_settings SET stt_url=%s WHERE settings_id=1", (body.stt_url,))
        if body.llm_url is not None:
            cur.execute("UPDATE pbx_gateway_settings SET llm_url=%s WHERE settings_id=1", (body.llm_url,))
        if body.tts_url is not None:
            cur.execute("UPDATE pbx_gateway_settings SET tts_url=%s WHERE settings_id=1", (body.tts_url,))
        if body.tts_voice is not None:
            cur.execute("UPDATE pbx_gateway_settings SET tts_voice=%s WHERE settings_id=1", (body.tts_voice,))
        if body.llm_model is not None:
            cur.execute("UPDATE pbx_gateway_settings SET llm_model=%s WHERE settings_id=1", (body.llm_model,))
        if body.webhook_url is not None:
            cur.execute("UPDATE pbx_gateway_settings SET webhook_url=%s WHERE settings_id=1", (body.webhook_url,))
        if body.webhook_secret:
            cur.execute("UPDATE pbx_gateway_settings SET webhook_secret=%s WHERE settings_id=1", (body.webhook_secret,))
        c.commit()
    return {"ok": True}


class BotIn(BaseModel):
    tenant_id: int
    name: str
    stt_url: str = ""
    tts_url: str = ""
    match_from: str = ""
    match_to: str = ""


@app.get("/api/voicebots")
def list_bots(tenant_id: Optional[int] = None, authorization: Optional[str] = Header(None)):
    auth(authorization)
    q = "SELECT * FROM pbx_voicebot"
    args = []
    if tenant_id:
        q += " WHERE tenant_id=%s"
        args.append(tenant_id)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(q, args)
        return list(cur.fetchall())


@app.post("/api/voicebots")
def create_bot(body: BotIn, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """INSERT INTO pbx_voicebot (tenant_id, name, stt_url, tts_url, match_from, match_to)
               VALUES (%s,%s,%s,%s,%s,%s) RETURNING *""",
            (body.tenant_id, body.name, body.stt_url, body.tts_url, body.match_from, body.match_to),
        )
        row = cur.fetchone()
        c.commit()
        return dict(row)


class IvrOptionIn(BaseModel):
    digit: str
    dest_type: str = "extension"
    dest: str


class IvrIn(BaseModel):
    tenant_id: int
    name: str
    timeout_seconds: int = 12
    timeout_dest_type: str = "voicemail"
    timeout_dest: str = ""
    prompt_text: str = ""
    options: List[IvrOptionIn] = Field(default_factory=list)


@app.get("/api/ivr")
def list_ivr(tenant_id: Optional[int] = None, authorization: Optional[str] = Header(None)):
    auth(authorization)
    q = """SELECT m.menu_id, m.tenant_id, m.name, m.timeout_seconds,
                  m.timeout_dest_type, m.timeout_dest, m.enabled,
                  COALESCE(m.prompt_text,'') AS prompt_text,
                  COALESCE(m.prompt_path,'') AS prompt_path,
                  o.digit, o.dest_type, o.destination
           FROM pbx_ivr_menu m
           LEFT JOIN pbx_ivr_option o ON o.menu_id = m.menu_id"""
    args = []
    if tenant_id:
        q += " WHERE m.tenant_id=%s"
        args.append(tenant_id)
    q += " ORDER BY m.name, o.digit"
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(q, args)
        return list(cur.fetchall())


@app.post("/api/ivr")
def create_ivr(body: IvrIn, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """INSERT INTO pbx_ivr_menu
               (tenant_id, name, timeout_seconds, timeout_dest_type, timeout_dest, prompt_text)
               VALUES (%s,%s,%s,%s,%s,%s) RETURNING *""",
            (body.tenant_id, body.name, body.timeout_seconds,
             body.timeout_dest_type, body.timeout_dest, body.prompt_text or ""),
        )
        menu = cur.fetchone()
        for opt in body.options:
            d = (opt.digit or "")[:1]
            if not d:
                continue
            cur.execute(
                """INSERT INTO pbx_ivr_option (menu_id, digit, dest_type, destination)
                   VALUES (%s,%s,%s,%s)""",
                (menu["menu_id"], d, opt.dest_type, opt.dest),
            )
        c.commit()
        return dict(menu)


@app.get("/api/cdr")
def list_cdr(limit: int = 50, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            "SELECT cdr_id, call_id, caller, callee, started_at, ended_at, "
            "duration_sec, disposition FROM pbx_cdr "
            "ORDER BY started_at DESC LIMIT %s",
            (min(max(limit, 1), 200),),
        )
        return list(cur.fetchall())


@app.get("/api/recordings")
def list_recordings(limit: int = 50, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            "SELECT recording_id, call_id, caller, callee, audio_path, duration_sec, created_at "
            "FROM pbx_recording ORDER BY created_at DESC LIMIT %s",
            (min(max(limit, 1), 200),),
        )
        return list(cur.fetchall())


@app.get("/api/bindings")
def list_bindings(authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            "SELECT aor, transport, source_ip, source_port, user_agent, expires_at "
            "FROM pbx_binding WHERE expires_at > now() ORDER BY aor"
        )
        return list(cur.fetchall())


@app.get("/api/queues")
def list_queues(authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """SELECT q.queue_id, q.name, q.timeout_seconds, q.overflow_dest,
                      q.ring_seconds, m.extension
               FROM pbx_queue q
               LEFT JOIN pbx_queue_member m ON m.queue_id = q.queue_id
               ORDER BY q.name, m.extension"""
        )
        return list(cur.fetchall())


@app.get("/api/holidays")
def list_holidays(authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            "SELECT holiday_id, tenant_id, holiday_date, name FROM pbx_holiday "
            "ORDER BY holiday_date"
        )
        return list(cur.fetchall())


@app.get("/api/mailboxes")
def list_mailboxes(authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            "SELECT box_id, tenant_id, mailbox, email, pin_hash FROM pbx_voicemail_box ORDER BY mailbox"
        )
        return list(cur.fetchall())


class MailboxIn(BaseModel):
    box_id: int
    email: str = ""
    pin: str = ""


@app.put("/api/mailboxes")
def put_mailbox(body: MailboxIn, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        if body.pin:
            cur.execute(
                "UPDATE pbx_voicemail_box SET email=%s, pin_hash=%s WHERE box_id=%s "
                "RETURNING box_id, mailbox, email, pin_hash",
                (body.email.strip(), body.pin.strip(), body.box_id),
            )
        else:
            cur.execute(
                "UPDATE pbx_voicemail_box SET email=%s WHERE box_id=%s "
                "RETURNING box_id, mailbox, email, pin_hash",
                (body.email.strip(), body.box_id),
            )
        row = cur.fetchone()
        if not row:
            raise HTTPException(404, "mailbox not found")
        c.commit()
        return dict(row)


@app.get("/api/voicemail")
def list_voicemail(limit: int = 30, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """SELECT m.message_id, b.mailbox, m.caller, m.duration_sec, m.transcript,
                      m.summary, m.email_sent, m.created_at
               FROM pbx_voicemail_message m
               JOIN pbx_voicemail_box b ON b.box_id = m.box_id
               ORDER BY m.created_at DESC LIMIT %s""",
            (min(max(limit, 1), 200),),
        )
        return list(cur.fetchall())


@app.get("/api/webhooks")
def list_webhooks(limit: int = 40, authorization: Optional[str] = Header(None)):
    auth(authorization)
    with db() as c, c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
        cur.execute(
            """SELECT event_id, event_type, call_id, caller, callee, disposition,
                      recording_path, delivered, attempts, last_error, created_at, delivered_at
               FROM pbx_webhook_event
               ORDER BY event_id DESC LIMIT %s""",
            (min(max(limit, 1), 200),),
        )
        return list(cur.fetchall())
