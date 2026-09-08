# SIPGW PBX admin — setup and configuration

The panel is a FastAPI app that **only writes PostgreSQL**. Phones keep talking
to `sipgw_app`. After a save, wait up to **60 seconds** (`pbx_refresh_seconds`)
for the gateway cache, or restart `sipgw_app`. Star-codes apply in memory at once
and still write the database asynchronously.

## 1. First-run (lab)

### 1.1 Database

```bash
./db/setup_postgres.sh
```

Creates role `sipgw` / password `sipgwtest`, database `sipgw`, schema, and
extensions **1001–1020**.

### 1.2 Directories and gateway

```bash
sudo mkdir -p /var/lib/sipgw/media /var/lib/sipgw/recordings
./build_app.sh
./sipgw_app gateway.ini
```

Confirm in `gateway.ini` (self only — no trunks or DIDs here):

- `db_enabled=1`
- `local_sip_ip` = LAN address of this host (example `192.168.13.196`)
- `local_media_ip` = a **different** address (example `127.0.0.1`)
- `[webrtc] enabled=0` until `certs/fullchain.pem` and `certs/privkey.pem` exist

SIP trunks, DID maps, and extensions are all created in this panel.

### 1.3 Admin panel

```bash
export SIPGW_ADMIN_TOKEN=changeme    # set a real token in production
export SIPGW_DB='host=127.0.0.1 port=5432 user=sipgw password=sipgwtest dbname=sipgw'
uvicorn admin.app:app --host 0.0.0.0 --port 8080
```

Open `http://192.168.13.196:8080`. Paste the token in the header **Token** field
(`changeme` unless you overrode `SIPGW_ADMIN_TOKEN`). All `/api/*` calls send
`Authorization: Bearer <token>`.

### 1.4 Workers (optional but required for TTS/email/CRM)

```bash
python3 workers/miniai_worker.py    # IVR/VM/bot WAV + STT/LLM/TTS
python3 workers/vm_notify.py         # VM email
python3 workers/crm_webhook.py     # CRM POST
```

### 1.5 Register a desk phone

| Field | Value |
|---|---|
| SIP server | `192.168.13.196` port `5060` UDP |
| Domain / realm | `worktual.tech` |
| User | `1001` |
| Password | `secret1001` (pattern `secret` + extension) |

Place a test call 1001 → 1002. **Live registrations** on the panel should show
the binding.

Browser softphone: `/phone` (JsSIP). Leave WebRTC disabled in INI until TLS is
configured; then set `[webrtc] enabled=1` and restart.

## 2. Panel sections

Work **top to bottom** for a new tenant: Tenants → Agents → Trunks → DIDs.

Set **Tenant** in the header bar so lists and creates apply to that client.

### Tenants

Creates a client: name, SIP domain, max agents, max trunks.
Lab seed already has tenant **worktual** (`tenant_id=1`, domain `worktual.tech`).
New agents must use a real `tenant_id` from this table (header **Tenant** field).

### Agents / extensions

| Field | Meaning |
|---|---|
| Tenant ID | Usually `1` |
| Extension | Dialable user part (`1001`) |
| Domain | Must match phone registrar domain |
| Password | Stored; HA1 is computed for digest |
| Outbound CLI | CLIP on PSTN; empty = extension |
| Record calls | Always-record this user (either party triggers stereo tap) |
| WebRTC / WSS allowed | Permit WS/WSS bindings |
| DND | Treat as busy (follow CFB) |
| CFU / CFB / CFNA / CFUR | Forward targets: extension, DID, or PSTN number. Empty = off |

**Create agent** inserts a new row. **Save DND / record / forwarding** updates an
existing row: copy `extension_id` from the table into **Save forwarding for ID**.

Phone-side equivalents: see [FEATURE_CODES.md](FEATURE_CODES.md). Those updates
do not need this form.

### DID routing

Inbound `To` user (and optional `From` match) → destination type. Create one row,
or paste CSV and **Upload DID list**:

```
918041999001,1001
918041999800,ivr,main
```

Copy `did_id` from the table to **Save DID** / **Delete DID**.

| Type | Destination field |
|---|---|
| `extension` | `1001` |
| `ivr` | menu name (`main`) |
| `queue` | queue name (`support`) |
| `voicemail` | mailbox (`1001`) |
| `voicebot` | bot name |
| `provider` | SIP trunk **name** for this tenant |

Seeded: `918041999001`→1001, `0` and `918041999800`→IVR `main`.

### SIP trunks

One row per ITSP (AIRTEL, BSNL, …). Multiple providers per tenant are supported.
`sip_proxy_host` is used both to send outbound INVITE and to recognise inbound
INVITE from that provider. `register_dids` is a comma list of numbers or
prefixes used to pick this trunk on outbound. After a new trunk with
**REGISTER to provider**, restart `sipgw_app` once.

### Voicebots

Name plus From/To match and STT/TTS URLs. DID type `voicebot` must point at
that name. Audio prompts are produced by `miniai_worker.py`.

### Auto-attendant (IVR)

The panel lists seeded menus. Menu `main` digits are in Postgres
(`pbx_ivr_option`). `prompt_text` is rendered to WAV by the MiniAI worker.

### Voicemail

| Action | How |
|---|---|
| Email / PIN | Box ID from the mailbox table, then **Save mailbox** |
| Retrieve | Dial `*97` / `97` / `5000`, PIN = mailbox unless changed |
| MWI | NOTIFY after a new message (SUBSCRIBE preferred) |

Leave email blank to skip SMTP. Worker still needs SMTP settings below.

### Live

- **Live registrations** — `pbx_binding` (AOR, transport, source IP/port, UA, expiry).
- **Queues** — queue definitions and members from the database.

If a phone does not appear, it is not registered (wrong domain/password) or
the binding expired.

### CDR / recordings

Read-only. Disposition and duration come from `pbx_cdr`. Recording paths are
under `/var/lib/sipgw/recordings` when recording was on.

### CRM webhooks

Read-only queue of `call.start`, `call.end`, `recording.ready`. Configure URL
and HMAC secret under **Settings**. `crm_webhook.py` POSTs JSON with header
`X-SIPGW-Signature` when a secret is set.

### Settings (SIP log + workers)

| Control | Effect |
|---|---|
| SIP log / SIP debug | Gateway verbosity (picked up on settings refresh) |
| SMTP * | VM-to-email |
| STT / TTS / LLM URLs | MiniAI endpoints (PCM16 8 kHz; TTS `POST /synthesize`; Ollama `/api/generate`) |
| TTS voice / LLM model | Worker options |
| Webhook URL / secret | CRM |

These URLs are **never** opened by `sipgw_app`.

## 3. Recommended configuration order

1. Confirm tenant `1` / domain `worktual.tech`.
2. Confirm agents 1001–1020 (or create extras).
3. Register two phones; check **Live**.
4. Call 1001↔1002.
5. Set CFU on 1002 to 1003 via admin or `*72`; call 1002; confirm 1003 rings.
6. Dial `0` for IVR; press 1.
7. Leave VM (busy 1001 or DID to voicemail); check MWI lamp and **Messages**.
8. Enable **Record calls** or in-call `*1`; hang up; check **Recordings**.
9. Only then point DIDs from the ITSP at extensions or IVR.

## 4. Troubleshooting

| Symptom | Check |
|---|---|
| Admin tables empty / 403 | Token field vs `SIPGW_ADMIN_TOKEN` |
| New agent cannot register | Domain/realm, password, `enabled`, wait for cache refresh |
| One-way audio | `local_sip_ip` ≠ `local_media_ip`; RTP latch; NAT source address |
| Admin save ignored | Wait 60 s or restart `sipgw_app` |
| IVR is a tone, no speech | `miniai_worker.py` running; TTS URL; `prompt_text` |
| No VM email | `vm_notify.py`, SMTP, mailbox email |
| Feature code does nothing | Dial from a **known extension**; `*78` not from the trunk |
| WebRTC phone fails | `[webrtc] enabled=1` needs certs; `/api/phone-config` WSS URL |
