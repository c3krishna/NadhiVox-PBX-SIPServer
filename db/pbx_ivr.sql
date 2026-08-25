-- Migration for databases created before IVR tables existed.
-- Safe to re-run. Fresh installs already apply this via pbx_schema.sql.

BEGIN;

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
    dow_mask             SMALLINT     NOT NULL DEFAULT 127,
    start_minute         INT          NOT NULL DEFAULT 0,
    end_minute           INT          NOT NULL DEFAULT 0,
    closed_dest_type     VARCHAR(16)  NOT NULL DEFAULT 'voicemail',
    closed_dest          VARCHAR(64)  NOT NULL DEFAULT '',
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

COMMIT;
