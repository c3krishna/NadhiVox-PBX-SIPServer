-- Laptop / LAN seed: extensions other users can REGISTER.
-- SIP server = this machine. Username = extension, password = secret<ext>.
-- Domain/realm = worktual.tech (gateway IP in the SIP URI also works).

INSERT INTO pbx_tenant (tenant_name, sip_domain, enabled, max_agents, max_trunks)
VALUES ('worktual', 'worktual.tech', TRUE, 50, 5)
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
       'secret' || e.ext, TRUE, FALSE, TRUE, 30, 20, 2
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
    no_answer_seconds   = 20,
    qualify_seconds     = 30,
    nat_use_source_addr = TRUE
WHERE tenant_id = 1
  AND extension IN (
      '1001','1002','1003','1004','1005',
      '1006','1007','1008','1009','1010',
      '1011','1012','1013','1014','1015',
      '1016','1017','1018','1019','1020');

INSERT INTO pbx_did (tenant_id, did, destination_type, destination, description)
VALUES
    (1, '918041999001', 'extension', '1001', 'DID for desk 1001'),
    (1, '918041999002', 'extension', '1002', 'DID for desk 1002')
ON CONFLICT (tenant_id, did) DO NOTHING;
