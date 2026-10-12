-- Star-codes (from db/pbx_vm_features.sql) for one tenant:  psql -v domain=nadhivox.in -f feature_codes.sql
INSERT INTO pbx_feature_code (tenant_id, code, action, enabled) VALUES
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*78', 'dnd_on', TRUE),
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*79', 'dnd_off', TRUE),
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*72', 'cfu', TRUE),
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*73', 'cfu_off', TRUE),
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*90', 'cfb', TRUE),
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*91', 'cfb_off', TRUE),
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*92', 'cfna', TRUE),
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*93', 'cfna_off', TRUE),
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*70', 'rec_on', TRUE),
    ((SELECT tenant_id FROM pbx_tenant WHERE sip_domain = :'domain'), '*71', 'rec_off', TRUE)
ON CONFLICT (tenant_id, code) DO UPDATE
    SET action = EXCLUDED.action, enabled = TRUE;
