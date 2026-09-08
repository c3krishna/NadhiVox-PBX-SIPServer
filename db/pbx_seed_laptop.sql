-- Laptop / LAN seed: extensions other users can REGISTER.
-- SIP server = this machine. Username = extension, password = secret<ext>.
-- Domain/realm = worktual.tech (gateway IP in the SIP URI also works).

INSERT INTO pbx_tenant (tenant_name, sip_domain, enabled, max_agents, max_trunks)
VALUES ('worktual', 'worktual.tech', TRUE, 50, 8)
ON CONFLICT (tenant_name) DO UPDATE
    SET sip_domain = EXCLUDED.sip_domain,
        enabled    = TRUE;

-- Desk phones 1001-1020. ON CONFLICT keeps existing rows; the UPDATE below
-- clears call-forwarding test flags so they behave as normal phones.
INSERT INTO pbx_extension
    (tenant_id, extension, sip_domain, display_name, realm, password,
     enabled, webrtc_allowed, nat_use_source_addr, qualify_seconds,
     no_answer_seconds, call_limit)
SELECT 1, e.ext, 'worktual.tech', 'Desk ' || e.ext, 'worktual.tech',
       'secret' || e.ext, TRUE, TRUE, TRUE, 30, 20, 2
FROM (VALUES
    ('1001'),('1002'),('1003'),('1004'),('1005'),
    ('1006'),('1007'),('1008'),('1009'),('1010'),
    ('1011'),('1012'),('1013'),('1014'),('1015'),
    ('1016'),('1017'),('1018'),('1019'),('1020')
) AS e(ext)
ON CONFLICT (tenant_id, extension, sip_domain) DO NOTHING;

UPDATE pbx_extension SET
    sip_domain          = 'worktual.tech',
    realm               = 'worktual.tech',
    enabled             = TRUE,
    dnd                 = FALSE,
    cf_unconditional    = '',
    cf_busy             = '',
    cf_no_answer        = '',
    cf_unreachable      = '',
    call_limit          = 2,
    webrtc_allowed      = TRUE,
    no_answer_seconds   = 20,
    qualify_seconds     = 30,
    nat_use_source_addr = TRUE
WHERE tenant_id = 1
  AND extension IN (
      '1001','1002','1003','1004','1005',
      '1006','1007','1008','1009','1010',
      '1011','1012','1013','1014','1015',
      '1016','1017','1018','1019','1020');

INSERT INTO pbx_sip_trunk
    (tenant_id, name, sip_proxy_host, sip_proxy_port, sip_domain,
     register_required, auth_username, auth_password, auth_realm,
     profile, codec_prefs, register_dids, enabled)
VALUES
    (1, 'AIRTEL', '192.168.12.166', 5060, '192.168.12.166',
     FALSE, '914440004429', '', '192.168.12.166',
     'airtel', 'PCMA,PCMU,G722', '914440004429', TRUE)
ON CONFLICT (tenant_id, name) DO UPDATE
    SET sip_proxy_host = EXCLUDED.sip_proxy_host,
        sip_proxy_port = EXCLUDED.sip_proxy_port,
        enabled = TRUE;

INSERT INTO pbx_did (tenant_id, did, destination_type, destination, description)
VALUES
    (1, '918041999001', 'extension', '1001', 'DID for desk 1001'),
    (1, '918041999002', 'extension', '1002', 'DID for desk 1002'),
    (1, '0',            'ivr',       'main', 'Internal auto-attendant'),
    (1, '918041999800', 'ivr',       'main', 'Main company IVR')
ON CONFLICT (tenant_id, did) DO NOTHING;

INSERT INTO pbx_ivr_menu
    (tenant_id, name, timeout_seconds, timeout_dest_type, timeout_dest,
     dow_mask, start_minute, end_minute, closed_dest_type, closed_dest, enabled,
     prompt_text)
VALUES
    (1, 'main', 12, 'voicemail', '1001', 127, 0, 0, 'voicemail', '1001', TRUE,
     'Press 1 for extension 1001, press 2 for extension 1002, press 3 for voicemail, or press 0 for the operator.')
ON CONFLICT (tenant_id, name) DO NOTHING;

UPDATE pbx_ivr_menu SET
    prompt_text = 'Press 1 for extension 1001, press 2 for extension 1002, press 3 for voicemail, or press 0 for the operator.'
WHERE tenant_id = 1 AND name = 'main' AND prompt_text = '';

INSERT INTO pbx_ivr_option (menu_id, digit, dest_type, destination)
SELECT m.menu_id, d.digit, d.dt, d.dest
FROM pbx_ivr_menu m
CROSS JOIN (VALUES
    ('1', 'extension', '1001'),
    ('2', 'extension', '1002'),
    ('3', 'voicemail', '1003'),
    ('0', 'extension', '1001')
) AS d(digit, dt, dest)
WHERE m.tenant_id = 1 AND m.name = 'main'
ON CONFLICT (menu_id, digit) DO NOTHING;

-- Sat+Sun all day: company DID goes to mailbox 1001 instead of the menu.
INSERT INTO pbx_time_route
    (tenant_id, match_did, dow_mask, start_minute, end_minute,
     dest_type, dest, priority, enabled)
SELECT 1, '918041999800', 65, 0, 1440, 'voicemail', '1001', 10, TRUE
WHERE NOT EXISTS (
    SELECT 1 FROM pbx_time_route
    WHERE tenant_id = 1 AND match_did = '918041999800' AND dow_mask = 65
);

INSERT INTO pbx_voicemail_box (tenant_id, mailbox, email, pin_hash)
VALUES (1, '1001', '', '1001'), (1, '1002', '', '1002'), (1, '1003', '', '1003')
ON CONFLICT (tenant_id, mailbox) DO NOTHING;

UPDATE pbx_voicemail_box SET pin_hash = mailbox WHERE pin_hash = '';

INSERT INTO pbx_holiday (tenant_id, holiday_date, name)
VALUES (1, DATE '2026-01-01', 'New Year')
ON CONFLICT (tenant_id, holiday_date) DO NOTHING;

-- Holiday overlay: company DID to voicemail on listed holiday dates.
INSERT INTO pbx_time_route
    (tenant_id, match_did, dow_mask, start_minute, end_minute,
     dest_type, dest, priority, enabled, holiday_only)
SELECT 1, '918041999800', 127, 0, 1440, 'voicemail', '1001', 20, TRUE, TRUE
WHERE NOT EXISTS (
    SELECT 1 FROM pbx_time_route
    WHERE tenant_id = 1 AND match_did = '918041999800' AND holiday_only = TRUE
);

INSERT INTO pbx_queue (tenant_id, name, timeout_seconds, overflow_dest_type, overflow_dest, ring_seconds)
VALUES (1, 'support', 60, 'voicemail', '1001', 15)
ON CONFLICT (tenant_id, name) DO NOTHING;

INSERT INTO pbx_queue_member (queue_id, extension)
SELECT q.queue_id, e.ext
FROM pbx_queue q
CROSS JOIN (VALUES ('1001'), ('1002')) AS e(ext)
WHERE q.tenant_id = 1 AND q.name = 'support'
ON CONFLICT (queue_id, extension) DO NOTHING;

INSERT INTO pbx_did (tenant_id, did, destination_type, destination, description)
VALUES (1, '918041999801', 'queue', 'support', 'Support queue')
ON CONFLICT (tenant_id, did) DO NOTHING;

UPDATE pbx_gateway_settings SET
    stt_url = CASE WHEN stt_url = '' THEN 'ws://miniai.worktual.tech:5400' ELSE stt_url END,
    tts_url = CASE WHEN tts_url = '' THEN 'http://miniai.worktual.tech:5410' ELSE tts_url END,
    llm_url = CASE WHEN llm_url = '' THEN 'http://miniai.worktual.tech:11434' ELSE llm_url END,
    tts_voice = CASE WHEN tts_voice = '' THEN 'af_heart' ELSE tts_voice END,
    llm_model = CASE WHEN llm_model IN ('', 'llama3.2') THEN 'qwen2.5:7b-instruct-q4_K_M' ELSE llm_model END
WHERE settings_id = 1;

INSERT INTO pbx_voicebot (tenant_id, name, match_to, stt_url, tts_url)
VALUES (1, 'demo-bot', '918041999900', '', '')
ON CONFLICT (tenant_id, name) DO NOTHING;

INSERT INTO pbx_did (tenant_id, did, destination_type, destination, description)
VALUES (1, '918041999900', 'voicebot', 'demo-bot', 'MiniAI voicebot')
ON CONFLICT (tenant_id, did) DO NOTHING;
