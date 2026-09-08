# SIPGW-B2BUA architecture

## 1. System context

```mermaid
flowchart LR
  subgraph lan [LAN]
    PH["Desk phones 1001–1020\nUDP SIP :5060"]
    ITSP["ITSP AIRTEL\n192.168.12.166:5060"]
    BR["Browser\nadmin + /phone"]
  end

  subgraph host [Laptop 192.168.13.196]
    SIP["sipgw_app\nSIP UDP :5060\nRTP + registrar"]
    ADM["admin FastAPI :8080"]
    W1["miniai_worker.py"]
    W2["vm_notify.py"]
    W3["crm_webhook.py"]
    PG[("Postgres :5432\ndb sipgw")]
    FS["/var/lib/sipgw/media\n/var/lib/sipgw/recordings"]
  end

  subgraph ai [miniai.worktual.tech]
    STT["STT WS :5400"]
    TTS["TTS HTTP :5410"]
    LLM["Ollama :11434"]
  end

  PH -->|SIP + RTP| SIP
  ITSP -->|SIP trunk| SIP
  BR -->|HTTP| ADM
  ADM --> PG
  SIP -->|exec_async| PG
  SIP --> FS
  W1 --> PG
  W1 --> FS
  W2 --> PG
  W3 --> PG
  W1 --> STT
  W1 --> TTS
  W1 --> LLM
  W2 --> STT
  W2 --> LLM
```

`sipgw_app` is a **B2BUA**, not a proxy: each call is two independent SIP dialogs
joined in `B2BPair`. The far end never sees the phone’s Contact; 200/ACK Contact
is this gateway.

## 2. Process roles

| Process | Threading | Talks to | Must not do |
|---|---|---|---|
| `sipgw_app` | One Boost.Asio `io_context` | SIP, RTP, Postgres async, WSS (if enabled) | HTTP to MiniAI, SMTP, CRM |
| `admin.app` (uvicorn :8080) | Python | Postgres, static HTML | SIP |
| `miniai_worker.py` | Python poll loop | Postgres, WAV files, STT/TTS/LLM | SIP |
| `vm_notify.py` | Python poll loop | Postgres, SMTP, STT/LLM | SIP |
| `crm_webhook.py` | Python poll loop | Postgres, CRM HTTPS | SIP |

## 3. Layers inside sipgw_app

```mermaid
flowchart TB
  INVITE[INVITE / REGISTER / SUBSCRIBE] --> REG[Registrar]
  INVITE --> R[ExtensionRouter]
  R -->|extension / DID / IVR / queue / VM / bot / FEATURE| B2B[B2BPair]
  R -->|no PBX match| INI[INI route / provider]
  B2B --> RTP[RTP relay + latch]
  B2B --> MA[MediaApps]
  MA --> TONE[tone / WAV / mix]
  MA --> REC[stereo recording]
  SIPQ[exec_async] --> PG[(PbxStore cache ← Postgres)]
  R --> PG
```

| Layer | Code | Responsibility |
|---|---|---|
| Registrar | `Registrar.hpp` | Digest REGISTER, bindings, `Allow-Events: message-summary` |
| SIP agent | `SIPAgent.hpp` | Dialogs, RTP sockets, SUBSCRIBE intercept, SIP INFO digits |
| Extension router | `ExtensionRouter.hpp` | Called number → destination (first match wins) |
| PbxStore | `PbxStore.hpp` | In-memory snapshot of extensions, DIDs, IVR, queues, VM |
| B2B | `sipgw_app.cpp` | Pair legs, CF/DND, transfer, conference, CDR |
| MediaApps | `MediaApps.hpp` | IVR, VM, MOH, feature tone, recording, 3-way mix |

## 4. Routing order (first match wins)

1. Feature codes (`*78`, `*72`+dest, `*97`, …) → `RouteResult::FEATURE` / `VM_RETRIEVE`
2. Bare extension (`1001`) → registered contact (observed source if NAT)
3. DID in `pbx_did` → extension / IVR / queue / voicemail / voicebot / provider / application
4. Registered caller dialling a PSTN number → INI provider
5. INI `[route.*]` (provider ↔ application peers)

Call-forward evaluation when the destination is an extension:

| Condition | Next hop |
|---|---|
| DND | `cf_busy` |
| CFU set | `cf_unconditional` (phone never rings) |
| no live binding | `cf_unreachable` |
| at `call_limit` | `cf_busy` |
| else | ring; arm `no_answer_seconds` |
| 486 / 600 / 603 | `cf_busy` |
| other 4xx–6xx | `cf_unreachable` |
| no-answer timer | CANCEL, then `cf_no_answer` |

Forwarding is capped at 5 hops with a visited-set so mutual CFU cannot loop.

## 5. Configuration sources

| What | Source of truth | When it applies |
|---|---|---|
| Listen IPs, capacity, WebRTC | `gateway.ini` | Process start |
| Tenants, agents, DIDs, trunks, CF, IVR, VM, bots | Postgres via admin | Cache refresh (60 s) or star-code (immediate) |
| Live registrations | `pbx_binding` + memory | REGISTER / expire |
| MiniAI / SMTP / CRM URLs | `pbx_gateway_settings` | Workers on their next poll |

`gateway.ini` holds **this host only** (listen IPs, DB conninfo, WebRTC listen).
Tenants, extensions, SIP trunks, and DID maps are created in the admin panel.

## 6. Media

- Codec on the wire: G.711 at 8 kHz (PCMA/PCMU; G.722 optional).
- Two RTP sockets per call: `local_sip_ip` (advertised in SDP) and `local_media_ip` (hairpin / inject). If they are equal, the second bind fails and audio is silent.
- Symmetric RTP latch: return path uses the **observed** RTP source, not the SDP address (NAT).
- Recording: stereo WAV if either party has `record_calls`, or in-call `*1`.
- Conference: PCM mix, max **3** legs (`*3`).

## 7. Seeded lab numbers

| DID / number | Type | Destination |
|---|---|---|
| 1001–1020 | extension | desk phones, password `secret<ext>` |
| 918041999001 / 002 | DID | 1001 / 1002 |
| 0 / 918041999800 | IVR | menu `main` |
| 918041999801 | queue | `support` (typical seed) |
| 918041999900 | voicebot | `demo-bot` (typical seed) |
| `*97` / 97 / 5000 | VM retrieve | caller’s mailbox |

Realm / SIP domain: `worktual.tech`. SIP server IP in the URI also works.
