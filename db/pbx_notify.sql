-- P7: VM-to-email + optional STT/LLM summary. Idempotent.

BEGIN;

ALTER TABLE pbx_voicemail_message
    ADD COLUMN IF NOT EXISTS summary TEXT NOT NULL DEFAULT '';
ALTER TABLE pbx_voicemail_message
    ADD COLUMN IF NOT EXISTS email_sent BOOLEAN NOT NULL DEFAULT FALSE;

ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS smtp_host VARCHAR(128) NOT NULL DEFAULT '';
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS smtp_port INT NOT NULL DEFAULT 587;
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS smtp_user VARCHAR(128) NOT NULL DEFAULT '';
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS smtp_pass VARCHAR(128) NOT NULL DEFAULT '';
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS smtp_from VARCHAR(160) NOT NULL DEFAULT '';
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS smtp_tls BOOLEAN NOT NULL DEFAULT TRUE;
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS stt_url TEXT NOT NULL DEFAULT '';
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS llm_url TEXT NOT NULL DEFAULT '';

COMMIT;
