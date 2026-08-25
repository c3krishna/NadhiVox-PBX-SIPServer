-- P2–P6: holidays, queues, CDR. Idempotent; apply after pbx_ivr.sql.

BEGIN;

ALTER TABLE pbx_did DROP CONSTRAINT IF EXISTS pbx_did_dest_type_chk;
ALTER TABLE pbx_did ADD CONSTRAINT pbx_did_dest_type_chk CHECK (destination_type IN
    ('extension','application','provider','voicemail','voicebot','ivr','queue'));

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

COMMIT;
