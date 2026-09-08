# Admin HTTP API

Base URL: `http://<host>:8080`. JSON unless noted. Authenticated routes require:

```
Authorization: Bearer <SIPGW_ADMIN_TOKEN>
```

Default token is `changeme`. Health and the softphone config are open.

| Method | Path | Purpose |
|---|---|---|
| GET | `/` | Admin HTML |
| GET | `/phone` | JsSIP softphone |
| GET | `/api/health` | `{ "ok": true }` |
| GET | `/api/phone-config` | `ws_url`, `sip_domain`, `stun` |
| GET/POST | `/api/tenants` | List / create tenant |
| GET/POST/PUT/DELETE | `/api/agents` | Extensions (`?tenant_id=`, `?extension_id=`) |
| GET/POST/PUT/DELETE | `/api/dids` | DID maps (`?tenant_id=`, `?did_id=`) |
| POST | `/api/dids/upload` | CSV bulk DID upload |
| GET/POST/PUT/DELETE | `/api/trunks` | SIP providers (`?tenant_id=`, `?trunk_id=`) |
| GET/POST | `/api/voicebots` | Voicebot rows |
| GET/POST | `/api/ivr` | IVR menus |
| GET | `/api/cdr` | Call detail records |
| GET | `/api/recordings` | Recording rows |
| GET | `/api/bindings` | Live registrations |
| GET | `/api/queues` | Queues |
| GET | `/api/holidays` | Holiday calendar |
| GET | `/api/mailboxes` | VM boxes |
| PUT | `/api/mailboxes` | Email / PIN (`box_id`) |
| GET | `/api/voicemail` | Messages |
| GET | `/api/webhooks` | Queued CRM events |
| GET/PUT | `/api/settings` | SIP log, SMTP, MiniAI URLs, webhook |

Create-agent JSON (subset): `tenant_id`, `extension`, `sip_domain`, `password`,
`outbound_cli`, `webrtc_allowed`, `dnd`, `record_calls`, `cf_unconditional`,
`cf_busy`, `cf_no_answer`, `cf_unreachable`.

PUT agent forwarding JSON: `extension_id`, `dnd`, `record_calls`,
`cf_unconditional`, `cf_busy`, `cf_no_answer`, `cf_unreachable`.

The gateway does **not** expose a SIP REST API. Call control is SIP only.
