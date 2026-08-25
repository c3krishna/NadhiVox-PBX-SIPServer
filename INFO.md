feat(pbx): DB-backed extension routing, symmetric RTP, call forwarding

Adds a PBX layer on top of the existing B2BUA. Subscriber config moves
from INI to PostgreSQL, registered endpoints become dialable, audio works
for endpoints behind NAT, and call forwarding is implemented.

Extension routing
- Registered contacts are now dialable. Previously registrar->lookup()
  was consulted only to detect a WS/WSS binding, so a UDP softphone could
  register, get its 200 OK, and never receive a call.
- INVITEs are built toward the observed source address rather than the
  Contact header, so endpoints behind NAT are reachable.
- DID mapping: extension | application | provider | voicemail.
- OPTIONS keepalive refreshes NAT pinholes and proves liveness.

PostgreSQL layer
- New schema: pbx_tenant, pbx_extension, pbx_did, pbx_binding.
  Park and voicemail tables are defined but not yet read by the gateway.
- Read-through cache: config loaded at startup and refreshed on a timer,
  never queried from the call path. Runtime writes use libpq async I/O on
  the existing io_context; no threads added.
- Bindings persist, so a restart no longer black-holes registered phones.

Symmetric RTP
- The relay return path latches onto the observed RTP source instead of
  the advertised SDP address. Guards: RTP version 2 check, minimum
  length, and first-latch-wins locking against media hijack.
- rtp_latch_mode=0 restores the previous SDP-only behaviour.

Call forwarding
- DND, CFU, CFB, CFNA, CF-unreachable, and per-extension call_limit.
- A forward target may be an extension, a DID, or an external number.
- 5-hop cap plus a visited set, so mutual forwarding is refused rather
  than becoming an unbounded INVITE loop.

Fixes
- Registrar digest auth: auth_param() located parameters by bare
  substring search, and "nonce=" also matches inside "cnonce=". Any
  endpoint ordering cnonce before nonce failed to authenticate with
  correct credentials. Now matched only at a parameter boundary.
- cf_busy never fired: this stack delivers final failure responses via
  proceeding_status(), not outgoing_call_status(). Both are now hooked.

New config keys, all defaulting to previous behaviour:
  db_enabled, db_conninfo, pbx_refresh_seconds, pbx_qualify_seconds,
  pbx_persist_bindings, rtp_latch_mode

NOTE: local_media_ip must differ from local_sip_ip. Each call binds two
RTP sockets, one per address; if they are equal the second bind fails and
the relay silently carries no audio.

Tests: 44 checks across tests/run_pbx_test.sh, tests/run_rtp_test.sh and
tests/run_forwarding_test.sh. db_enabled=0 verified byte-identical.
