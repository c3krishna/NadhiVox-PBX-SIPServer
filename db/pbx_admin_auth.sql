-- PBX admin sign-in: platform owner (super_admin, all tenants) and tenant admins (exactly one tenant).
-- Applied by the admin service at start (idempotent); also usable with psql.
CREATE TABLE IF NOT EXISTS pbx_admin_user (
    user_id              SERIAL PRIMARY KEY,
    email                VARCHAR(255) NOT NULL,
    name                 VARCHAR(128) NOT NULL DEFAULT '',
    role                 VARCHAR(16)  NOT NULL,
    tenant_id            INT          NULL REFERENCES pbx_tenant(tenant_id) ON DELETE CASCADE,
    password_hash        TEXT         NOT NULL,
    must_change_password BOOLEAN      NOT NULL DEFAULT TRUE,
    enabled              BOOLEAN      NOT NULL DEFAULT TRUE,
    failed_logins        INT          NOT NULL DEFAULT 0,
    locked_until         TIMESTAMPTZ  NULL,
    last_login_at        TIMESTAMPTZ  NULL,
    created_at           TIMESTAMPTZ  NOT NULL DEFAULT now(),
    CONSTRAINT pbx_admin_user_role CHECK (
        (role = 'super_admin' AND tenant_id IS NULL) OR (role = 'tenant_admin' AND tenant_id IS NOT NULL))
);
CREATE UNIQUE INDEX IF NOT EXISTS pbx_admin_user_email ON pbx_admin_user (lower(email));

CREATE TABLE IF NOT EXISTS pbx_admin_session (
    token_hash  CHAR(64)     PRIMARY KEY,          -- sha256 of the cookie value; the value itself is never stored
    user_id     INT          NOT NULL REFERENCES pbx_admin_user(user_id) ON DELETE CASCADE,
    created_at  TIMESTAMPTZ  NOT NULL DEFAULT now(),
    expires_at  TIMESTAMPTZ  NOT NULL,
    ip          VARCHAR(64)  NOT NULL DEFAULT '',
    user_agent  VARCHAR(255) NOT NULL DEFAULT ''
);
CREATE INDEX IF NOT EXISTS pbx_admin_session_user ON pbx_admin_session (user_id);

CREATE TABLE IF NOT EXISTS pbx_admin_audit (
    audit_id   BIGSERIAL    PRIMARY KEY,
    at         TIMESTAMPTZ  NOT NULL DEFAULT now(),
    user_id    INT          NULL,
    actor      VARCHAR(255) NOT NULL,              -- email, or "service" for the API token
    role       VARCHAR(16)  NOT NULL,
    tenant_id  INT          NULL,                  -- tenant the change applies to (NULL = platform)
    action     VARCHAR(64)  NOT NULL,
    target     VARCHAR(255) NOT NULL DEFAULT '',
    result     VARCHAR(16)  NOT NULL DEFAULT 'ok',
    ip         VARCHAR(64)  NOT NULL DEFAULT ''
);
CREATE INDEX IF NOT EXISTS pbx_admin_audit_tenant_at ON pbx_admin_audit (tenant_id, at DESC);

-- two-step sign-in (TOTP, RFC 6238): required for platform admins, optional for tenant admins
ALTER TABLE pbx_admin_user ADD COLUMN IF NOT EXISTS totp_secret VARCHAR(64) NULL;
ALTER TABLE pbx_admin_user ADD COLUMN IF NOT EXISTS totp_enabled BOOLEAN NOT NULL DEFAULT FALSE;
ALTER TABLE pbx_admin_user ADD COLUMN IF NOT EXISTS totp_last_step BIGINT NOT NULL DEFAULT 0;     -- a code is accepted once
ALTER TABLE pbx_admin_user ADD COLUMN IF NOT EXISTS recovery_hashes TEXT[] NOT NULL DEFAULT '{}';  -- sha256 of unused recovery codes
ALTER TABLE pbx_admin_session ADD COLUMN IF NOT EXISTS mfa_pending BOOLEAN NOT NULL DEFAULT FALSE;
ALTER TABLE pbx_admin_session ADD COLUMN IF NOT EXISTS mfa_failures INT NOT NULL DEFAULT 0;

-- the mailbox an extension belongs to (one extension per mailbox and tenant); set by the mail platform / webmail
ALTER TABLE pbx_extension ADD COLUMN IF NOT EXISTS email VARCHAR(255) NULL;
CREATE UNIQUE INDEX IF NOT EXISTS pbx_extension_tenant_email ON pbx_extension (tenant_id, lower(email)) WHERE email IS NOT NULL;
