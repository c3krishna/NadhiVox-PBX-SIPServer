# SIPGW PBX — Phase 1 (extension routing + symmetric RTP + call forwarding)

**44/44 checks passing across three suites.** `db_enabled=0` still reproduces
the original INI-only behaviour exactly.

Built additively on your existing pure-C++ stack. `db_enabled=0` reproduces
the previous behaviour exactly; nothing in the legacy INI path was rewritten.

## New files
| File | Purpose |
|---|---|
| `db/pbx_schema.sql` | PostgreSQL schema. Phase 1 tables are live; park/voicemail tables are defined but unread. |
| `db/pbx_seed_test.sql` | Test fixtures (4 extensions, 3 DIDs). |
| `include/telephony/PgDatabase.hpp` | libpq access. `exec_sync` = startup only; `exec_async` = non-blocking, driven by the same `io_context` as SIP/RTP. |
| `include/telephony/PbxStore.hpp` | In-memory snapshot of extensions/DIDs. Refresh is atomic by swap — a failed refresh keeps the old snapshot rather than emptying the PBX. |
| `include/telephony/ExtensionRouter.hpp` | Called number → registered contact / DID target / no-match. |
| `tests/test_pbx_routing.py` | 10 end-to-end checks over real UDP. |
| `tests/run_pbx_test.sh` | Brings up Postgres, seeds, runs the gateway and the suite. |
| `tests/test_rtp_latching.py` | Full call with real RTP through a NAT'd endpoint. |
| `tests/run_rtp_test.sh` | A/B harness: runs the media test with latching off, then on. |
| `tests/test_call_forwarding.py` | 19 checks: CFU, DND, CFB, CFNA, unreachable, call limit, loop guard. |
| `tests/run_forwarding_test.sh` | Seeds the forwarding fixtures and runs the suite. |

## Modified files (all additive)
- `Config.hpp` / `IniConfigLoader.hpp` — five `[gateway]` keys: `db_enabled`,
  `db_conninfo`, `pbx_refresh_seconds`, `pbx_qualify_seconds`,
  `pbx_persist_bindings`.
- `Registrar.hpp` — `load_extensions()`, `restore_binding()`, binding-change
  hook, plus the digest parser fix below.
- `SIPAgent.hpp` — `send_raw()` for out-of-dialog OPTIONS, plus symmetric
  RTP latching (`maybe_latch_rtp`) on the peer-facing relay socket.
- `sipgw_app.cpp` — PBX routing ahead of the INI path; DB bring-up; refresh
  and qualify timers.

## Config
```ini
[gateway]
db_enabled=1
db_conninfo=host=127.0.0.1 port=5432 user=sipgw password=... dbname=sipgw
pbx_refresh_seconds=60
pbx_qualify_seconds=30
pbx_persist_bindings=1
rtp_latch_mode=1        ; 0=off (legacy) 1=latch-once+lock 2=allow re-latch
```

**`local_media_ip` must differ from `local_sip_ip`.** Each call binds two RTP
sockets — one on each address — so if they are equal the second bind fails
and the relay silently carries no audio. Found the hard way while building
the media test.
When `db_enabled=1`, DB extensions replace INI `[account.*]` so there is one
source of truth for who may register.

## Bugs found and fixed during this work
1. **Digest parameter parsing (pre-existing, in `Registrar.hpp`).**
   `auth_param()` located a parameter with a bare substring search for
   `"<key>="`. `nonce=` is a substring of `cnonce=`, so any endpoint that
   emits `cnonce` before `nonce` had its nonce read as the cnonce value and
   failed authentication with correct credentials. RFC 7616 imposes no
   ordering on these parameters. Now matched only at a parameter boundary.
   Covered by the `cnonce precedes nonce` test.
2. **Null `io_service` on first async query (introduced during this work).**
   `PgDatabase` was constructed before `app.io` existed; the first
   `exec_async` aborted on a null `IOService::Pointer`. `app.io` now created
   before anything that registers a descriptor with it.
3. **Timer startup landed in the wrong function (introduced during this
   work).** `sipgw_app.cpp` contains two identical
   `app.expiry_timer->wait(...)` lines — one inside `expire_tick()`, one in
   `main()`. The first patch matched the wrong one, so the refresh/qualify
   timers were never armed and would have been re-created every 30s.

## Symmetric RTP latching — how the direction was established

The two relay endpoints are named for the socket traffic *arrives* on, not
the socket it leaves by, which reads backwards. Resolved from the code
rather than guessed, then confirmed by the A/B media test:

| Member | Bound on | Faces | Role |
|---|---|---|---|
| `udp_socket_rtp_local_` / `local_rtp_end_point_` | `local_sip_ip` | the **peer** (carrier or phone) | address advertised in our SDP |
| `udp_socket_rtp_remote_` / `remote_rtp_end_point_` | `local_media_ip` | the **app** (other B2BUA leg) | what `app_inject_rtp_end_point()` returns |
| `relay_rtp_local_end_point_` | — | — | where peer-arriving audio goes = other leg's inject address |
| `relay_rtp_remote_end_point_` | — | — | where app-arriving audio goes = **peer's SDP address** ← latched |

Only `relay_rtp_remote_end_point_` is latched. `relay_rtp_local_end_point_`
is set by us and no remote party can influence it, so latching it would add
risk for no benefit.

Guards: mode 0 disables entirely; packets under 12 bytes are ignored; the
RTP version field must be 2 (rejects STUN and scanner traffic); and in mode
1 the first latch wins and locks, so an attacker who finds the media port
cannot redirect the return path. All four are covered by tests.

**A/B result** (`tests/run_rtp_test.sh`), same call both times:
- `rtp_latch_mode=0` → phone→carrier audio flows, carrier→phone is lost.
  The classic one-way-audio failure, reproduced deliberately.
- `rtp_latch_mode=1` → both directions flow, 9/9 including anti-hijack.

The A case matters as much as the B case: without reproducing the failure
first, a green B run would not prove the latch was doing anything.

## Call forwarding

Evaluation order for an inbound call to an extension:

| Condition | Follows |
|---|---|
| `dnd = true` | `cf_busy` |
| `cf_unconditional` set | `cf_unconditional` (phone never rung) |
| no live binding | `cf_unreachable` |
| at `call_limit` | `cf_busy` |
| otherwise | ring, arm the no-answer timer |

Then, driven by the endpoint:

| Outcome | Follows |
|---|---|
| `486` / `600` / `603` | `cf_busy` |
| other 4xx–6xx | `cf_unreachable` |
| `no_answer_seconds` elapses | CANCEL the leg, then `cf_no_answer` |

A forward target may be another extension, a DID (resolved through
`pbx_did`), or an external number (routed via the INI provider rules).

**Guards.** At most 5 hops, and any target already visited on the call is
refused. Two extensions forwarding to each other is a misconfiguration
people create by accident; without both guards it becomes an unbounded
INVITE loop. Tested with a real mutual-CFU pair (1010 ↔ 1011).

**Extension names, not pointers.** The forwarding context stores extension
*names* and re-reads the store at every hop. `PbxStore` swaps its maps
wholesale on refresh, so a cached `PbxExtension*` held for the life of a
call would dangle. Re-reading also means a forward target edited mid-call
takes effect on the next hop.

## Bug found while building forwarding
**Final failure responses arrive on the wrong callback.** A `486` from an
endpoint is delivered to `proceeding_status()`, not `outgoing_call_status()`
— confirmed from a real trace showing `proceeding 486` followed by `ended`.
The first implementation hooked only `outgoing_call_status()`, so `cf_busy`
silently never fired. Both callbacks are now hooked through one helper, so
the behaviour no longer depends on that quirk.

## Not built yet (honest scope)
- **No `Diversion` / `History-Info` header** on forwarded INVITEs. The
  forwarded leg presents the original caller, but the destination cannot
  tell the call was diverted or by whom. `SIPWriter` has no builder for
  these headers; adding one is self-contained but was out of scope here.
- Parallel forking to multiple contacts (currently dials the first
  non-WebRTC binding).
- Call forwarding, voicemail, park, MWI, DTMF decode, feature codes.
- Nonce `nc` replay tracking (a captured Authorization is replayable for up
  to 300s).
- `next_hairpin_port++` still never wraps or frees.
