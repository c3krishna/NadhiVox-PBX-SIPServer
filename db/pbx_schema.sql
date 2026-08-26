-- =====================================================================
-- SIPGW PBX Schema (PostgreSQL)
--
-- Phase 1 (USED NOW): pbx_tenant, pbx_extension, pbx_did, pbx_binding
-- Phase 2+ (DEFINED, NOT YET READ BY CODE): pbx_park_orbit,
--          pbx_voicemail_box, pbx_voicemail_message, pbx_feature_code
--
-- Defined early on purpose: adding them now costs nothing and avoids a
-- second migration against a live PBX later. Nothing in the C++ reads
-- the Phase 2+ tables yet.
--
-- Loading model:
--   * pbx_extension / pbx_did / pbx_tenant are CACHED IN MEMORY at
--     startup and refreshed on a timer. They are never queried from
--     the call path.
--   * pbx_binding is written asynchronously at runtime (registration
--     churn) and read once at startup to survive restarts.
-- =====================================================================

BEGIN;

-- ---------------------------------------------------------------------
-- 1. Tenants
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS pbx_tenant (
    tenant_id       SERIAL PRIMARY KEY,
    tenant_name     VARCHAR(64)  NOT NULL UNIQUE,
    sip_domain      VARCHAR(128) NOT NULL,
    enabled         BOOLEAN      NOT NULL DEFAULT TRUE,
    created_at      TIMESTAMPTZ  NOT NULL DEFAULT now()
);

-- ---------------------------------------------------------------------
-- 2. Extensions (phones / softphones that REGISTER to us)
--
--    ha1 is MD5(username:realm:password) per RFC 2617. Store ha1 and
--    leave password NULL in production; password is a convenience for
--    seeding, and the loader derives ha1 from it when ha1 is empty.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS pbx_extension (
    extension_id        BIGSERIAL PRIMARY KEY,
    tenant_id           INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    extension           VARCHAR(32)  NOT NULL,
    sip_domain          VARCHAR(128) NOT NULL,
    display_name        VARCHAR(128) NOT NULL DEFAULT '',
    realm               VARCHAR(128) NOT NULL DEFAULT '',
    ha1                 CHAR(32),
    password            VARCHAR(128),
    enabled             BOOLEAN      NOT NULL DEFAULT TRUE,
    max_contacts        SMALLINT     NOT NULL DEFAULT 3,
    webrtc_allowed      BOOLEAN      NOT NULL DEFAULT FALSE,

    -- NAT / reachability
    nat_use_source_addr BOOLEAN      NOT NULL DEFAULT TRUE,
    qualify_seconds     INT          NOT NULL DEFAULT 30,

    -- call handling
    no_answer_seconds   INT          NOT NULL DEFAULT 20,
    outbound_cli        VARCHAR(32)  NOT NULL DEFAULT '',
    call_limit          SMALLINT     NOT NULL DEFAULT 2,

    -- Phase 2 feature state (columns live here; logic not built yet)
    dnd                 BOOLEAN      NOT NULL DEFAULT FALSE,
    cf_unconditional    VARCHAR(64)  NOT NULL DEFAULT '',
    cf_busy             VARCHAR(64)  NOT NULL DEFAULT '',
    cf_no_answer        VARCHAR(64)  NOT NULL DEFAULT '',
    cf_unreachable      VARCHAR(64)  NOT NULL DEFAULT '',
    vm_enabled          BOOLEAN      NOT NULL DEFAULT FALSE,
    record_calls        BOOLEAN      NOT NULL DEFAULT FALSE,
    agent_label         VARCHAR(64)  NOT NULL DEFAULT '',

    updated_at          TIMESTAMPTZ  NOT NULL DEFAULT now(),
    CONSTRAINT pbx_extension_aor_uniq UNIQUE (tenant_id, extension, sip_domain)
);

CREATE INDEX IF NOT EXISTS pbx_extension_enabled_idx
    ON pbx_extension (enabled);

-- ---------------------------------------------------------------------
-- 3. DID -> destination mapping
--
--    destination_type:
--      'extension'   -> destination = pbx_extension.extension
--      'application' -> destination = [application.NAME] from gateway.ini
--      'provider'    -> destination = [provider.NAME]    from gateway.ini
--      'voicemail'   -> destination = mailbox            (Phase 2)
--
--    Keeping application/provider names pointing at INI means the DB
--    owns *subscriber* data while the INI keeps owning *peer transport*
--    data (hosts, ports, allowed_ips). Those change on completely
--    different schedules and by different people.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS pbx_did (
    did_id            BIGSERIAL PRIMARY KEY,
    tenant_id         INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    did               VARCHAR(32)  NOT NULL,
    destination_type  VARCHAR(16)  NOT NULL,
    destination       VARCHAR(64)  NOT NULL,
    enabled           BOOLEAN      NOT NULL DEFAULT TRUE,
    description       VARCHAR(128) NOT NULL DEFAULT '',
    match_from        VARCHAR(32)  NOT NULL DEFAULT '',
    match_to          VARCHAR(32)  NOT NULL DEFAULT '',
    updated_at        TIMESTAMPTZ  NOT NULL DEFAULT now(),
    CONSTRAINT pbx_did_uniq UNIQUE (tenant_id, did),
    CONSTRAINT pbx_did_dest_type_chk CHECK (destination_type IN
        ('extension','application','provider','voicemail','voicebot','ivr','queue'))
);

CREATE INDEX IF NOT EXISTS pbx_did_lookup_idx ON pbx_did (did, enabled);

-- ---------------------------------------------------------------------
-- 4. Location service (RFC 3261 s10.3) -- persisted contact bindings
--
--    source_ip / source_port are the OBSERVED packet source, not the
--    Contact header. For any endpoint behind NAT the Contact header
--    carries an unroutable private address; these two columns are what
--    the router actually dials.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS pbx_binding (
    binding_id    BIGSERIAL PRIMARY KEY,
    aor           VARCHAR(160) NOT NULL,
    contact_uri   TEXT         NOT NULL,
    transport     VARCHAR(8)   NOT NULL DEFAULT 'UDP',
    source_ip     VARCHAR(45)  NOT NULL,
    source_port   INT          NOT NULL,
    call_id       TEXT         NOT NULL DEFAULT '',
    cseq          BIGINT       NOT NULL DEFAULT 0,
    user_agent    TEXT         NOT NULL DEFAULT '',
    expires_at    TIMESTAMPTZ  NOT NULL,
    updated_at    TIMESTAMPTZ  NOT NULL DEFAULT now(),
    CONSTRAINT pbx_binding_uniq UNIQUE (aor, contact_uri)
);

CREATE INDEX IF NOT EXISTS pbx_binding_aor_idx     ON pbx_binding (aor);
CREATE INDEX IF NOT EXISTS pbx_binding_expiry_idx  ON pbx_binding (expires_at);

-- =====================================================================
-- Phase 2+ tables: created now, not yet read by the gateway.
-- =====================================================================

CREATE TABLE IF NOT EXISTS pbx_feature_code (
    feature_id    BIGSERIAL PRIMARY KEY,
    tenant_id     INT         NOT NULL REFERENCES pbx_tenant(tenant_id),
    code          VARCHAR(16) NOT NULL,
    action        VARCHAR(32) NOT NULL,
    enabled       BOOLEAN     NOT NULL DEFAULT TRUE,
    CONSTRAINT pbx_feature_code_uniq UNIQUE (tenant_id, code)
);

CREATE TABLE IF NOT EXISTS pbx_park_orbit (
    orbit_id        BIGSERIAL PRIMARY KEY,
    tenant_id       INT         NOT NULL REFERENCES pbx_tenant(tenant_id),
    orbit           VARCHAR(16) NOT NULL,
    timeout_seconds INT         NOT NULL DEFAULT 90,
    enabled         BOOLEAN     NOT NULL DEFAULT TRUE,
    CONSTRAINT pbx_park_orbit_uniq UNIQUE (tenant_id, orbit)
);

CREATE TABLE IF NOT EXISTS pbx_voicemail_box (
    box_id        BIGSERIAL PRIMARY KEY,
    tenant_id     INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    mailbox       VARCHAR(32)  NOT NULL,
    pin_hash      VARCHAR(64)  NOT NULL DEFAULT '',
    email         VARCHAR(160) NOT NULL DEFAULT '',
    greeting_path TEXT         NOT NULL DEFAULT '',
    max_seconds   INT          NOT NULL DEFAULT 120,
    CONSTRAINT pbx_voicemail_box_uniq UNIQUE (tenant_id, mailbox)
);

CREATE TABLE IF NOT EXISTS pbx_voicemail_message (
    message_id   BIGSERIAL PRIMARY KEY,
    box_id       BIGINT       NOT NULL REFERENCES pbx_voicemail_box(box_id),
    caller       VARCHAR(64)  NOT NULL DEFAULT '',
    audio_path   TEXT         NOT NULL,
    duration_sec INT          NOT NULL DEFAULT 0,
    is_new       BOOLEAN      NOT NULL DEFAULT TRUE,
    transcript   TEXT         NOT NULL DEFAULT '',
    summary      TEXT         NOT NULL DEFAULT '',
    email_sent   BOOLEAN      NOT NULL DEFAULT FALSE,
    created_at   TIMESTAMPTZ  NOT NULL DEFAULT now()
);

CREATE INDEX IF NOT EXISTS pbx_vm_msg_box_idx
    ON pbx_voicemail_message (box_id, is_new);

-- ---------------------------------------------------------------------
-- Tenant limits + SIP trunks (max 5 per tenant, enforced in app + CHECK)
-- ---------------------------------------------------------------------
ALTER TABLE pbx_tenant ADD COLUMN IF NOT EXISTS max_agents INT NOT NULL DEFAULT 50;
ALTER TABLE pbx_tenant ADD COLUMN IF NOT EXISTS max_trunks SMALLINT NOT NULL DEFAULT 5;
ALTER TABLE pbx_extension ADD COLUMN IF NOT EXISTS record_calls BOOLEAN NOT NULL DEFAULT FALSE;
ALTER TABLE pbx_extension ADD COLUMN IF NOT EXISTS agent_label VARCHAR(64) NOT NULL DEFAULT '';
ALTER TABLE pbx_did ADD COLUMN IF NOT EXISTS match_from VARCHAR(32) NOT NULL DEFAULT '';
ALTER TABLE pbx_did ADD COLUMN IF NOT EXISTS match_to VARCHAR(32) NOT NULL DEFAULT '';

CREATE TABLE IF NOT EXISTS pbx_sip_trunk (
    trunk_id            BIGSERIAL PRIMARY KEY,
    tenant_id           INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    name                VARCHAR(64)  NOT NULL,
    sip_proxy_host      VARCHAR(128) NOT NULL,
    sip_proxy_port      INT          NOT NULL DEFAULT 5060,
    sip_domain          VARCHAR(128) NOT NULL DEFAULT '',
    outbound_proxy_host VARCHAR(128) NOT NULL DEFAULT '',
    outbound_proxy_port INT          NOT NULL DEFAULT 0,
    register_required   BOOLEAN      NOT NULL DEFAULT TRUE,
    auth_username       VARCHAR(128) NOT NULL DEFAULT '',
    auth_password       VARCHAR(128) NOT NULL DEFAULT '',
    auth_realm          VARCHAR(128) NOT NULL DEFAULT '',
    register_expires    INT          NOT NULL DEFAULT 3600,
    pivot_number        VARCHAR(32)  NOT NULL DEFAULT '',
    profile             VARCHAR(32)  NOT NULL DEFAULT 'generic',
    codec_prefs         VARCHAR(64)  NOT NULL DEFAULT 'PCMA,PCMU',
    register_dids       TEXT         NOT NULL DEFAULT '',
    enabled             BOOLEAN      NOT NULL DEFAULT TRUE,
    CONSTRAINT pbx_sip_trunk_uniq UNIQUE (tenant_id, name)
);

CREATE TABLE IF NOT EXISTS pbx_recording (
    recording_id  BIGSERIAL PRIMARY KEY,
    tenant_id     INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    call_id       VARCHAR(160) NOT NULL DEFAULT '',
    caller        VARCHAR(64)  NOT NULL DEFAULT '',
    callee        VARCHAR(64)  NOT NULL DEFAULT '',
    audio_path    TEXT         NOT NULL,
    duration_sec  INT          NOT NULL DEFAULT 0,
    created_at    TIMESTAMPTZ  NOT NULL DEFAULT now()
);

CREATE TABLE IF NOT EXISTS pbx_voicebot (
    bot_id        BIGSERIAL PRIMARY KEY,
    tenant_id     INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    name          VARCHAR(64)  NOT NULL,
    stt_url       TEXT         NOT NULL DEFAULT '',
    tts_url       TEXT         NOT NULL DEFAULT '',
    llm_url       TEXT         NOT NULL DEFAULT '',
    match_from    VARCHAR(32)  NOT NULL DEFAULT '',
    match_to      VARCHAR(32)  NOT NULL DEFAULT '',
    enabled       BOOLEAN      NOT NULL DEFAULT TRUE,
    CONSTRAINT pbx_voicebot_uniq UNIQUE (tenant_id, name)
);

CREATE TABLE IF NOT EXISTS pbx_gateway_settings (
    settings_id      SMALLINT PRIMARY KEY DEFAULT 1,
    sip_log_enabled  BOOLEAN NOT NULL DEFAULT TRUE,
    sip_debug        BOOLEAN NOT NULL DEFAULT FALSE,
    rtp_record_dir   TEXT    NOT NULL DEFAULT '/var/lib/sipgw/recordings',
    media_dir        TEXT    NOT NULL DEFAULT '/var/lib/sipgw/media',
    admin_token      VARCHAR(128) NOT NULL DEFAULT '',
    smtp_host        VARCHAR(128) NOT NULL DEFAULT '',
    smtp_port        INT          NOT NULL DEFAULT 587,
    smtp_user        VARCHAR(128) NOT NULL DEFAULT '',
    smtp_pass        VARCHAR(128) NOT NULL DEFAULT '',
    smtp_from        VARCHAR(160) NOT NULL DEFAULT '',
    smtp_tls         BOOLEAN      NOT NULL DEFAULT TRUE,
    stt_url          TEXT         NOT NULL DEFAULT '',
    llm_url          TEXT         NOT NULL DEFAULT '',
    webhook_url      TEXT         NOT NULL DEFAULT '',
    webhook_secret   VARCHAR(128) NOT NULL DEFAULT '',
    tts_url          TEXT         NOT NULL DEFAULT '',
    tts_voice        VARCHAR(64)  NOT NULL DEFAULT 'af_heart',
    llm_model        VARCHAR(64)  NOT NULL DEFAULT 'qwen2.5:7b-instruct-q4_K_M'
);

INSERT INTO pbx_gateway_settings (settings_id)
VALUES (1) ON CONFLICT (settings_id) DO NOTHING;

-- ---------------------------------------------------------------------
-- Auto-attendant (IVR) + time-of-day overlay
-- ---------------------------------------------------------------------
-- Existing databases created before this revision still have the old
-- DID CHECK; drop/re-add is idempotent.
ALTER TABLE pbx_did DROP CONSTRAINT IF EXISTS pbx_did_dest_type_chk;
ALTER TABLE pbx_did ADD CONSTRAINT pbx_did_dest_type_chk CHECK (destination_type IN
    ('extension','application','provider','voicemail','voicebot','ivr','queue'));

CREATE TABLE IF NOT EXISTS pbx_ivr_menu (
    menu_id              BIGSERIAL PRIMARY KEY,
    tenant_id            INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    name                 VARCHAR(64)  NOT NULL,
    timeout_seconds      INT          NOT NULL DEFAULT 12,
    timeout_dest_type    VARCHAR(16)  NOT NULL DEFAULT 'voicemail',
    timeout_dest         VARCHAR(64)  NOT NULL DEFAULT '',
    -- bit0=Sun .. bit6=Sat; 127 = every day. start=end=0 means always open.
    dow_mask             SMALLINT     NOT NULL DEFAULT 127,
    start_minute         INT          NOT NULL DEFAULT 0,
    end_minute           INT          NOT NULL DEFAULT 0,
    closed_dest_type     VARCHAR(16)  NOT NULL DEFAULT 'voicemail',
    closed_dest          VARCHAR(64)  NOT NULL DEFAULT '',
    prompt_text          TEXT         NOT NULL DEFAULT '',
    prompt_path          TEXT         NOT NULL DEFAULT '',
    enabled              BOOLEAN      NOT NULL DEFAULT TRUE,
    CONSTRAINT pbx_ivr_menu_uniq UNIQUE (tenant_id, name)
);

CREATE TABLE IF NOT EXISTS pbx_ivr_option (
    option_id     BIGSERIAL PRIMARY KEY,
    menu_id       BIGINT      NOT NULL REFERENCES pbx_ivr_menu(menu_id) ON DELETE CASCADE,
    digit         CHAR(1)     NOT NULL,
    dest_type     VARCHAR(16) NOT NULL,
    destination   VARCHAR(64) NOT NULL,
    CONSTRAINT pbx_ivr_option_uniq UNIQUE (menu_id, digit)
);

-- When a row matches the current weekday/clock it overrides the DID dest.
-- No matching row => keep the DID destination (after-hours default).
CREATE TABLE IF NOT EXISTS pbx_time_route (
    route_id       BIGSERIAL PRIMARY KEY,
    tenant_id      INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    match_did      VARCHAR(32)  NOT NULL DEFAULT '',
    dow_mask       SMALLINT     NOT NULL DEFAULT 127,
    start_minute   INT          NOT NULL DEFAULT 0,
    end_minute     INT          NOT NULL DEFAULT 1440,
    dest_type      VARCHAR(16)  NOT NULL,
    dest           VARCHAR(64)  NOT NULL,
    priority       INT          NOT NULL DEFAULT 0,
    enabled        BOOLEAN      NOT NULL DEFAULT TRUE
);

CREATE INDEX IF NOT EXISTS pbx_time_route_did_idx ON pbx_time_route (match_did, enabled);

ALTER TABLE pbx_time_route ADD COLUMN IF NOT EXISTS holiday_only BOOLEAN NOT NULL DEFAULT FALSE;

CREATE TABLE IF NOT EXISTS pbx_holiday (
    holiday_id    BIGSERIAL PRIMARY KEY,
    tenant_id     INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    holiday_date  DATE         NOT NULL,
    name          VARCHAR(64)  NOT NULL DEFAULT '',
    CONSTRAINT pbx_holiday_uniq UNIQUE (tenant_id, holiday_date)
);

CREATE TABLE IF NOT EXISTS pbx_queue (
    queue_id            BIGSERIAL PRIMARY KEY,
    tenant_id           INT          NOT NULL REFERENCES pbx_tenant(tenant_id),
    name                VARCHAR(64)  NOT NULL,
    timeout_seconds     INT          NOT NULL DEFAULT 60,
    overflow_dest_type  VARCHAR(16)  NOT NULL DEFAULT 'voicemail',
    overflow_dest       VARCHAR(64)  NOT NULL DEFAULT '',
    ring_seconds        INT          NOT NULL DEFAULT 15,
    enabled             BOOLEAN      NOT NULL DEFAULT TRUE,
    CONSTRAINT pbx_queue_uniq UNIQUE (tenant_id, name)
);

CREATE TABLE IF NOT EXISTS pbx_queue_member (
    member_id   BIGSERIAL PRIMARY KEY,
    queue_id    BIGINT      NOT NULL REFERENCES pbx_queue(queue_id) ON DELETE CASCADE,
    extension   VARCHAR(32) NOT NULL,
    CONSTRAINT pbx_queue_member_uniq UNIQUE (queue_id, extension)
);

CREATE TABLE IF NOT EXISTS pbx_cdr (
    cdr_id         BIGSERIAL PRIMARY KEY,
    tenant_id      INT          NOT NULL DEFAULT 1,
    call_id        VARCHAR(160) NOT NULL DEFAULT '',
    caller         VARCHAR(64)  NOT NULL DEFAULT '',
    callee         VARCHAR(64)  NOT NULL DEFAULT '',
    started_at     TIMESTAMPTZ  NOT NULL DEFAULT now(),
    ended_at       TIMESTAMPTZ,
    duration_sec   INT          NOT NULL DEFAULT 0,
    disposition    VARCHAR(32)  NOT NULL DEFAULT 'trying',
    recording_path TEXT         NOT NULL DEFAULT ''
);

CREATE INDEX IF NOT EXISTS pbx_cdr_started_idx ON pbx_cdr (started_at DESC);

CREATE TABLE IF NOT EXISTS pbx_webhook_event (
    event_id        BIGSERIAL PRIMARY KEY,
    tenant_id       INT          NOT NULL DEFAULT 1,
    event_type      VARCHAR(32)  NOT NULL,
    call_id         VARCHAR(160) NOT NULL DEFAULT '',
    caller          VARCHAR(64)  NOT NULL DEFAULT '',
    callee          VARCHAR(64)  NOT NULL DEFAULT '',
    disposition     VARCHAR(32)  NOT NULL DEFAULT '',
    recording_path  TEXT         NOT NULL DEFAULT '',
    delivered       BOOLEAN      NOT NULL DEFAULT FALSE,
    attempts        INT          NOT NULL DEFAULT 0,
    last_error      TEXT         NOT NULL DEFAULT '',
    created_at      TIMESTAMPTZ  NOT NULL DEFAULT now(),
    delivered_at    TIMESTAMPTZ
);

CREATE INDEX IF NOT EXISTS pbx_webhook_pending_idx
    ON pbx_webhook_event (event_id) WHERE NOT delivered;

CREATE TABLE IF NOT EXISTS pbx_bot_turn (
    turn_id      BIGSERIAL PRIMARY KEY,
    call_id      VARCHAR(160) NOT NULL,
    audio_path   TEXT         NOT NULL DEFAULT '',
    reply_path   TEXT         NOT NULL DEFAULT '',
    transcript   TEXT         NOT NULL DEFAULT '',
    reply_text   TEXT         NOT NULL DEFAULT '',
    status       VARCHAR(16)  NOT NULL DEFAULT 'queued',
    created_at   TIMESTAMPTZ  NOT NULL DEFAULT now()
);

CREATE INDEX IF NOT EXISTS pbx_bot_turn_status_idx
    ON pbx_bot_turn (status, turn_id);

COMMIT;
