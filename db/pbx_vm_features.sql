-- Default PIN = mailbox number (change in admin).
-- Star-code documentation for DND / call-forward / always-record.

BEGIN;

UPDATE pbx_voicemail_box
   SET pin_hash = mailbox
 WHERE pin_hash = '' OR pin_hash IS NULL;

INSERT INTO pbx_feature_code (tenant_id, code, action, enabled) VALUES
    (1, '*78', 'dnd_on', TRUE),
    (1, '*79', 'dnd_off', TRUE),
    (1, '*72', 'cfu', TRUE),
    (1, '*73', 'cfu_off', TRUE),
    (1, '*90', 'cfb', TRUE),
    (1, '*91', 'cfb_off', TRUE),
    (1, '*92', 'cfna', TRUE),
    (1, '*93', 'cfna_off', TRUE),
    (1, '*70', 'rec_on', TRUE),
    (1, '*71', 'rec_off', TRUE)
ON CONFLICT (tenant_id, code) DO UPDATE
    SET action = EXCLUDED.action, enabled = TRUE;

COMMIT;
