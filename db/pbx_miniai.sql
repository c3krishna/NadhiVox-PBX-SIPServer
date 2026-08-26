-- MiniAI STT (WebSocket), TTS, LLM. Idempotent.

BEGIN;

ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS tts_url TEXT NOT NULL DEFAULT '';
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS tts_voice VARCHAR(64) NOT NULL DEFAULT 'af_heart';
ALTER TABLE pbx_gateway_settings
    ADD COLUMN IF NOT EXISTS llm_model VARCHAR(64) NOT NULL DEFAULT 'qwen2.5:7b-instruct-q4_K_M';

ALTER TABLE pbx_ivr_menu
    ADD COLUMN IF NOT EXISTS prompt_text TEXT NOT NULL DEFAULT '';
ALTER TABLE pbx_ivr_menu
    ADD COLUMN IF NOT EXISTS prompt_path TEXT NOT NULL DEFAULT '';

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

GRANT ALL ON TABLE pbx_bot_turn TO sipgw;
GRANT ALL ON SEQUENCE pbx_bot_turn_turn_id_seq TO sipgw;
GRANT ALL ON TABLE pbx_ivr_menu TO sipgw;
GRANT ALL ON TABLE pbx_voicemail_box TO sipgw;

UPDATE pbx_gateway_settings SET
    stt_url = CASE WHEN stt_url = '' THEN 'ws://miniai.worktual.tech:5400' ELSE stt_url END,
    tts_url = CASE WHEN tts_url = '' THEN 'http://miniai.worktual.tech:5410' ELSE tts_url END,
    llm_url = CASE WHEN llm_url = '' THEN 'http://miniai.worktual.tech:11434' ELSE llm_url END,
    llm_model = CASE WHEN llm_model IN ('', 'llama3.2') THEN 'qwen2.5:7b-instruct-q4_K_M' ELSE llm_model END
WHERE settings_id = 1;

UPDATE pbx_ivr_menu SET
    prompt_text = 'Press 1 for extension 1001, press 2 for extension 1002, press 3 for voicemail, or press 0 for the operator.'
WHERE name = 'main' AND prompt_text = '';

COMMIT;
