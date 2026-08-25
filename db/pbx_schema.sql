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
    updated_at        TIMESTAMPTZ  NOT NULL DEFAULT now(),
    CONSTRAINT pbx_did_uniq UNIQUE (tenant_id, did),
    CONSTRAINT pbx_did_dest_type_chk CHECK (destination_type IN
        ('extension','application','provider','voicemail'))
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
    created_at   TIMESTAMPTZ  NOT NULL DEFAULT now()
);

CREATE INDEX IF NOT EXISTS pbx_vm_msg_box_idx
    ON pbx_voicemail_message (box_id, is_new);

COMMIT;
