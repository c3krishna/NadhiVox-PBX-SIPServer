# SIPGW-B2BUA application documents

This folder is the delivery pack for the laptop PBX (`sipgw_app` + Postgres +
admin + workers). Use it with [DEPLOYMENT.md](../DEPLOYMENT.md) (hosts, ports,
start order) and the root [README.md](../README.md) (INI B2BUA routing).

| Document | Audience | What it covers |
|---|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | Architects, ops | Processes, layers, threading, data stores |
| [CALL_FLOWS.md](CALL_FLOWS.md) | QA, SIP integrators | SIP / RTP / worker sequences |
| [ADMIN_MANUAL.md](ADMIN_MANUAL.md) | Admins | First-run setup and every admin-panel section |
| [FEATURE_CODES.md](FEATURE_CODES.md) | End users, trainers | Star-codes and in-call DTMF |
| [ADMIN_API.md](ADMIN_API.md) | Integrators | HTTP API used by the panel |

## What this system is

A **C++14 single-threaded SIP B2BUA** with a Postgres-backed PBX:

- Desk phones **1001–1020** register to `192.168.13.196:5060` (UDP), domain `worktual.tech`.
- The gateway answers, routes, records, and mixes audio on **one** SIP/RTP thread.
- Slow work (STT, TTS, LLM, SMTP, CRM HTTP) runs in **Python workers** that poll Postgres.
- The admin panel writes Postgres only. `sipgw_app` reloads that cache every `pbx_refresh_seconds` (default 60). Star-codes patch memory immediately.

## Hard constraints

1. Never block HTTP or WebSocket on the `sipgw_app` thread.
2. `local_sip_ip` and `local_media_ip` in `gateway.ini` **must differ**.
3. Do not enable `[webrtc] enabled=1` until TLS certs exist under `certs/`.
