-- =====================================================================
-- SIPGW Configuration Schema
-- Service-provider parameters, registrar bindings, WebRTC/TURN config
-- All configuration is read ONCE at process startup (requirement #8).
-- Engine: InnoDB, charset utf8mb4
-- =====================================================================

CREATE DATABASE IF NOT EXISTS sipgw
  DEFAULT CHARACTER SET utf8mb4
  DEFAULT COLLATE utf8mb4_unicode_ci;
USE sipgw;

-- ---------------------------------------------------------------------
-- 1. Service providers (carriers / upstream trunks)
--    Replaces the hardcoded SIP_GW_TYPE (TATA_SIP / AIRTEL_SIP / ...)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS service_provider (
  sp_id               INT UNSIGNED     NOT NULL AUTO_INCREMENT,
  sp_name             VARCHAR(64)      NOT NULL,               -- 'AIRTEL', 'BSNL', ...
  sp_type             ENUM('SIP_TRUNK','IMS','PSTN_GW')
                                       NOT NULL DEFAULT 'SIP_TRUNK',
  enabled             TINYINT(1)       NOT NULL DEFAULT 1,
  -- SIP signaling
  sip_proxy_host      VARCHAR(255)     NOT NULL,               -- registrar / outbound proxy
  sip_proxy_port      SMALLINT UNSIGNED NOT NULL DEFAULT 5060,
  sip_transport       ENUM('UDP','TCP','TLS') NOT NULL DEFAULT 'UDP',
  sip_domain          VARCHAR(255)     NOT NULL,               -- e.g. bangalore.relianceims.in
  outbound_proxy_host VARCHAR(255)     NULL,
  outbound_proxy_port SMALLINT UNSIGNED NULL,
  -- Registration credentials
  register_required   TINYINT(1)       NOT NULL DEFAULT 1,
  auth_username       VARCHAR(128)     NULL,
  auth_password       VARCHAR(256)     NULL,                   -- store encrypted at rest
  auth_realm          VARCHAR(255)     NULL,
  register_expires    INT UNSIGNED     NOT NULL DEFAULT 3600,  -- seconds
  reregister_interval_min INT UNSIGNED NOT NULL DEFAULT 10,    -- REGISTER_TIME_INTERVAL_IN_MIN
  pivot_number        VARCHAR(32)      NULL,
  -- Media
  rtp_ip              VARCHAR(45)      NULL,                   -- media IP if different from signaling
  rtp_port_start      INT UNSIGNED     NOT NULL DEFAULT 10000,
  rtp_port_end        INT UNSIGNED     NOT NULL DEFAULT 20000,
  codec_prefs         VARCHAR(128)     NOT NULL DEFAULT 'PCMA,PCMU', -- ordered list
  dtmf_mode           ENUM('RFC2833','INBAND','INFO') NOT NULL DEFAULT 'RFC2833',
  send_sdp_in_ringing TINYINT(1)       NOT NULL DEFAULT 0,     -- your 183/180 SDP flag
  -- Health check (your INVITE health-check mechanism)
  health_check_enabled TINYINT(1)      NOT NULL DEFAULT 0,
  health_check_interval_sec INT UNSIGNED NOT NULL DEFAULT 60,
  created_at          TIMESTAMP        NOT NULL DEFAULT CURRENT_TIMESTAMP,
  updated_at          TIMESTAMP        NOT NULL DEFAULT CURRENT_TIMESTAMP
                                       ON UPDATE CURRENT_TIMESTAMP,
  PRIMARY KEY (sp_id),
  UNIQUE KEY uk_sp_name (sp_name)
) ENGINE=InnoDB;

-- ---------------------------------------------------------------------
-- 2. DIDs to register per provider (replaces RegisterDIDs[MAX_DID])
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS sp_register_did (
  did_id        INT UNSIGNED NOT NULL AUTO_INCREMENT,
  sp_id         INT UNSIGNED NOT NULL,
  did_number    VARCHAR(32)  NOT NULL,
  enabled       TINYINT(1)   NOT NULL DEFAULT 1,
  -- runtime status written back by the gateway
  reg_status    ENUM('IDLE','REGISTERING','REGISTERED','FAILED')
                             NOT NULL DEFAULT 'IDLE',
  last_reg_time DATETIME     NULL,
  last_reg_code SMALLINT     NULL,        -- last SIP response code (200/401/403/...)
  PRIMARY KEY (did_id),
  UNIQUE KEY uk_sp_did (sp_id, did_number),
  CONSTRAINT fk_did_sp FOREIGN KEY (sp_id)
    REFERENCES service_provider (sp_id) ON DELETE CASCADE
) ENGINE=InnoDB;

-- ---------------------------------------------------------------------
-- 3. Gateway instance config (replaces gw_his_config style per-server rows:
--    server id, control port, channel offset, capacity, UNS IP, local IPs)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS gateway_instance (
  gw_id               INT UNSIGNED NOT NULL AUTO_INCREMENT,
  gw_name             VARCHAR(64)  NOT NULL,
  local_sip_ip        VARCHAR(45)  NOT NULL,
  local_sip_port      SMALLINT UNSIGNED NOT NULL DEFAULT 5060,
  local_media_ip      VARCHAR(45)  NOT NULL,     -- local_ip_address1_
  control_port        SMALLINT UNSIGNED NOT NULL,
  channel_offset      INT UNSIGNED NOT NULL DEFAULT 0,
  capacity            INT UNSIGNED NOT NULL DEFAULT 100,
  uns_udp_ip          VARCHAR(45)  NULL,
  uns_udp_port        SMALLINT UNSIGNED NOT NULL DEFAULT 55007,
  enabled             TINYINT(1)   NOT NULL DEFAULT 1,
  PRIMARY KEY (gw_id),
  UNIQUE KEY uk_gw_name (gw_name)
) ENGINE=InnoDB;

-- ---------------------------------------------------------------------
-- 4. Registrar: local SIP accounts (endpoints that REGISTER *to us*,
--    replacing Asterisk's sip.conf / pjsip endpoints)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS sip_account (
  account_id    INT UNSIGNED NOT NULL AUTO_INCREMENT,
  username      VARCHAR(128) NOT NULL,          -- AOR user part
  domain        VARCHAR(255) NOT NULL,          -- AOR domain
  password      VARCHAR(256) NOT NULL,          -- plain (encrypt at rest) OR
  ha1           CHAR(32)     NULL,              -- precomputed MD5(user:realm:pass); preferred
  realm         VARCHAR(255) NOT NULL,
  enabled       TINYINT(1)   NOT NULL DEFAULT 1,
  max_contacts  TINYINT UNSIGNED NOT NULL DEFAULT 3,
  webrtc_allowed TINYINT(1)  NOT NULL DEFAULT 1, -- may register over WSS
  created_at    TIMESTAMP    NOT NULL DEFAULT CURRENT_TIMESTAMP,
  PRIMARY KEY (account_id),
  UNIQUE KEY uk_aor (username, domain)
) ENGINE=InnoDB;

-- ---------------------------------------------------------------------
-- 5. Registrar location service (contact bindings, RFC 3261 §10.3)
--    Written by the gateway at runtime; also survives restarts.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS registrar_binding (
  binding_id    BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
  account_id    INT UNSIGNED NOT NULL,
  contact_uri   VARCHAR(512) NOT NULL,          -- full Contact URI
  transport     ENUM('UDP','TCP','TLS','WS','WSS') NOT NULL DEFAULT 'UDP',
  source_ip     VARCHAR(45)  NOT NULL,          -- observed source (NAT-safe target)
  source_port   SMALLINT UNSIGNED NOT NULL,
  call_id       VARCHAR(256) NOT NULL,
  cseq          INT UNSIGNED NOT NULL,
  expires_at    DATETIME     NOT NULL,
  user_agent    VARCHAR(256) NULL,
  PRIMARY KEY (binding_id),
  KEY idx_account (account_id),
  KEY idx_expiry  (expires_at),
  CONSTRAINT fk_bind_acct FOREIGN KEY (account_id)
    REFERENCES sip_account (account_id) ON DELETE CASCADE
) ENGINE=InnoDB;

-- ---------------------------------------------------------------------
-- 6. WebRTC / ICE / TURN configuration
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS webrtc_config (
  cfg_id            INT UNSIGNED NOT NULL AUTO_INCREMENT,
  gw_id             INT UNSIGNED NOT NULL,
  ws_listen_ip      VARCHAR(45)  NOT NULL DEFAULT '0.0.0.0',
  ws_listen_port    SMALLINT UNSIGNED NOT NULL DEFAULT 8089,  -- wss for SIP over WebSocket (RFC 7118)
  tls_cert_path     VARCHAR(512) NOT NULL,
  tls_key_path      VARCHAR(512) NOT NULL,
  dtls_cert_path    VARCHAR(512) NOT NULL,      -- for DTLS-SRTP fingerprint
  dtls_key_path     VARCHAR(512) NOT NULL,
  stun_server       VARCHAR(255) NULL,          -- e.g. stun:stun.l.google.com:19302
  turn_server       VARCHAR(255) NULL,          -- turn:turn.worktual.tech:3478
  turn_transport    ENUM('udp','tcp','tls') NOT NULL DEFAULT 'udp',
  turn_username     VARCHAR(128) NULL,
  turn_password     VARCHAR(256) NULL,
  turn_use_rest_auth TINYINT(1)  NOT NULL DEFAULT 0,  -- coturn REST API ephemeral creds
  turn_rest_secret  VARCHAR(256) NULL,
  ice_lite          TINYINT(1)   NOT NULL DEFAULT 0,
  rtp_port_start    INT UNSIGNED NOT NULL DEFAULT 20000,
  rtp_port_end      INT UNSIGNED NOT NULL DEFAULT 30000,
  opus_enabled      TINYINT(1)   NOT NULL DEFAULT 1,
  PRIMARY KEY (cfg_id),
  KEY idx_gw (gw_id),
  CONSTRAINT fk_wrtc_gw FOREIGN KEY (gw_id)
    REFERENCES gateway_instance (gw_id) ON DELETE CASCADE
) ENGINE=InnoDB;

-- ---------------------------------------------------------------------
-- 7. Notification config (your existing SMS/Email alert queries, normalized)
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS notification_config (
  notif_id      INT UNSIGNED NOT NULL AUTO_INCREMENT,
  gw_id         INT UNSIGNED NOT NULL,
  notif_type    ENUM('SMS','EMAIL') NOT NULL,
  enabled       TINYINT(1)   NOT NULL DEFAULT 1,
  endpoint      VARCHAR(512) NOT NULL,   -- SMS API URL or SMTP relay
  credentials   VARCHAR(512) NULL,
  recipients    TEXT         NOT NULL,   -- comma-separated
  PRIMARY KEY (notif_id),
  CONSTRAINT fk_notif_gw FOREIGN KEY (gw_id)
    REFERENCES gateway_instance (gw_id) ON DELETE CASCADE
) ENGINE=InnoDB;

-- ---------------------------------------------------------------------
-- Sample seed data
-- ---------------------------------------------------------------------
INSERT INTO gateway_instance
  (gw_name, local_sip_ip, local_sip_port, local_media_ip, control_port, channel_offset, capacity, uns_udp_ip)
VALUES
  ('sipgw-01', '10.0.53.2', 5060, '10.0.53.3', 10001, 0, 500, '10.0.53.10')
ON DUPLICATE KEY UPDATE gw_name = gw_name;

INSERT INTO service_provider
  (sp_name, sip_proxy_host, sip_proxy_port, sip_domain,
   register_required, auth_username, auth_password, auth_realm,
   register_expires, reregister_interval_min, codec_prefs)
VALUES
  ('AIRTEL', 'ims.airtel.in', 5060, 'ims.airtel.in',
   1, '918041111111', 'changeme', 'ims.airtel.in',
   3600, 10, 'PCMA,PCMU')
ON DUPLICATE KEY UPDATE sp_name = sp_name;

INSERT INTO sip_account (username, domain, password, ha1, realm)
VALUES ('agent1001', 'worktual.tech', 'changeme',
        MD5('agent1001:worktual.tech:changeme'), 'worktual.tech')
ON DUPLICATE KEY UPDATE username = username;
