-- Test seed data. Passwords are plaintext here purely so the test can
-- compute digests; production seeds ha1 and leaves password NULL.
INSERT INTO pbx_tenant (tenant_name, sip_domain)
VALUES ('worktual', 'worktual.tech')
ON CONFLICT (tenant_name) DO NOTHING;

INSERT INTO pbx_extension
    (tenant_id, extension, sip_domain, display_name, realm, password,
     enabled, webrtc_allowed, nat_use_source_addr, qualify_seconds)
VALUES
    (1, '1001', 'worktual.tech', 'Desk 1001', 'worktual.tech', 'secret1001',
     TRUE, FALSE, TRUE, 3),
    (1, '1002', 'worktual.tech', 'Desk 1002', 'worktual.tech', 'secret1002',
     TRUE, FALSE, TRUE, 3),
    (1, '1003', 'worktual.tech', 'Desk 1003 (never registers)',
     'worktual.tech', 'secret1003', TRUE, FALSE, TRUE, 3),
    (1, '1004', 'worktual.tech', 'Desk 1004', 'worktual.tech', 'secret1004',
     TRUE, FALSE, TRUE, 3)
ON CONFLICT (tenant_id, extension, sip_domain) DO NOTHING;

INSERT INTO pbx_did (tenant_id, did, destination_type, destination, description)
VALUES
    (1, '918041999001', 'extension', '1001', 'DID for desk 1001'),
    (1, '918041999002', 'extension', '1002', 'DID for desk 1002'),
    (1, '918041999888', 'application', 'vsbc1', 'DID routed to an SBC peer')
ON CONFLICT (tenant_id, did) DO NOTHING;

-- ---------------------------------------------------------------------
-- Call-forwarding fixtures
-- 1002 is the destination that answers in every forwarding case.
-- ---------------------------------------------------------------------
INSERT INTO pbx_extension
    (tenant_id, extension, sip_domain, display_name, realm, password,
     enabled, nat_use_source_addr, qualify_seconds, no_answer_seconds,
     dnd, cf_unconditional, cf_busy, cf_no_answer, cf_unreachable, call_limit)
VALUES
    -- CFU: never rings, forwards straight to 1002
    (1, '1005', 'worktual.tech', 'CFU test', 'worktual.tech', 'secret1005',
     TRUE, TRUE, 600, 20, FALSE, '1002', '', '', '', 2),
    -- DND: treated as busy, follows cf_busy
    (1, '1006', 'worktual.tech', 'DND test', 'worktual.tech', 'secret1006',
     TRUE, TRUE, 600, 20, TRUE, '', '1002', '', '', 2),
    -- CFNA: registers, rings, never answers; 2s timer then forwards
    (1, '1007', 'worktual.tech', 'CFNA test', 'worktual.tech', 'secret1007',
     TRUE, TRUE, 600, 2, FALSE, '', '', '1002', '', 2),
    -- CFB: registers, answers 486 Busy Here
    (1, '1008', 'worktual.tech', 'CFB test', 'worktual.tech', 'secret1008',
     TRUE, TRUE, 600, 20, FALSE, '', '1002', '', '', 2),
    -- CF-UNREACHABLE: never registers
    (1, '1009', 'worktual.tech', 'Unreachable test', 'worktual.tech',
     'secret1009', TRUE, TRUE, 600, 20, FALSE, '', '', '', '1002', 2),
    -- Mutual CFU pair: must be refused by the loop guard, not looped
    (1, '1010', 'worktual.tech', 'Loop A', 'worktual.tech', 'secret1010',
     TRUE, TRUE, 600, 20, FALSE, '1011', '', '', '', 2),
    (1, '1011', 'worktual.tech', 'Loop B', 'worktual.tech', 'secret1011',
     TRUE, TRUE, 600, 20, FALSE, '1010', '', '', '', 2),
    -- No forwarding configured and never registers: must be rejected
    (1, '1012', 'worktual.tech', 'No forward', 'worktual.tech', 'secret1012',
     TRUE, TRUE, 600, 20, FALSE, '', '', '', '', 2),
    -- CFU to a DID that maps back to an extension (forward via DID path)
    (1, '1013', 'worktual.tech', 'CFU via DID', 'worktual.tech', 'secret1013',
     TRUE, TRUE, 600, 20, FALSE, '918041999002', '', '', '', 2)
ON CONFLICT (tenant_id, extension, sip_domain) DO NOTHING;

-- 1002 is the shared forward destination across every test case, and the
-- harness does not hang up between cases, so give it headroom. The call
-- limit itself is exercised separately by 1014 below.
UPDATE pbx_extension SET call_limit = 20 WHERE extension = '1002';

-- call_limit=1: the second concurrent call must follow cf_busy.
INSERT INTO pbx_extension
    (tenant_id, extension, sip_domain, display_name, realm, password,
     enabled, nat_use_source_addr, qualify_seconds, no_answer_seconds,
     dnd, cf_unconditional, cf_busy, cf_no_answer, cf_unreachable, call_limit)
VALUES
    (1, '1014', 'worktual.tech', 'Call limit test', 'worktual.tech',
     'secret1014', TRUE, TRUE, 600, 20, FALSE, '', '1002', '', '', 1)
ON CONFLICT (tenant_id, extension, sip_domain) DO NOTHING;

INSERT INTO pbx_voicemail_box (tenant_id, mailbox, email)
VALUES (1, '1003', '1003@worktual.tech')
ON CONFLICT (tenant_id, mailbox) DO NOTHING;

INSERT INTO pbx_did (tenant_id, did, destination_type, destination, description)
VALUES (1, '918041999003', 'voicemail', '1003', 'VM for 1003')
ON CONFLICT (tenant_id, did) DO NOTHING;

INSERT INTO pbx_voicebot (tenant_id, name, match_to, stt_url, tts_url)
VALUES (1, 'demo-bot', '918041999900', '', '')
ON CONFLICT (tenant_id, name) DO NOTHING;
