-- P8: CRM outbound webhooks. Idempotent.

BEGIN;

ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS webhook_url TEXT NOT NULL DEFAULT '';
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS webhook_secret VARCHAR(128) NOT NULL DEFAULT '';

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

GRANT ALL ON TABLE pbx_webhook_event TO sipgw;
GRANT ALL ON SEQUENCE pbx_webhook_event_event_id_seq TO sipgw;

COMMIT;
