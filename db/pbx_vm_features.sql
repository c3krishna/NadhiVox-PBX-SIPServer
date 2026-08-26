-- Default PIN = mailbox number (change in admin).

BEGIN;

UPDATE pbx_voicemail_box
   SET pin_hash = mailbox
 WHERE pin_hash = '' OR pin_hash IS NULL;

COMMIT;
