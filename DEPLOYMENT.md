# SIPGW-B2BUA deployment

Laptop PBX (`192.168.13.196`) plus MiniAI (`miniai.worktual.tech`).
`sipgw_app` never calls STT/TTS/LLM. Python workers do.

## Host view

```mermaid
flowchart LR
  subgraph lan [LAN]
    PH["Desk phones 1001-1020"]
    ITSP["ITSP AIRTEL\n192.168.12.166:5060"]
  end

  subgraph laptop [Laptop 192.168.13.196]
    SIP["sipgw_app\nSIP UDP :5060"]
    ADM["admin FastAPI :8080"]
    W1["miniai_worker.py"]
    W2["vm_notify.py"]
    W3["crm_webhook.py"]
    PG["Postgres 127.0.0.1:5432"]
    FS["/var/lib/sipgw/media"]
  end

  subgraph miniai [miniai.worktual.tech]
    STT["STT WebSocket :5400"]
    TTS["TTS HTTP :5410"]
    LLM["Ollama :11434"]
  end

  PH -->|SIP + RTP| SIP
  ITSP -->|SIP trunk| SIP
  SIP --> PG
  SIP --> FS
  ADM --> PG
  W1 --> PG
  W1 --> FS
  W2 --> PG
  W3 --> PG
  W1 -->|PCM16 8kHz WS| STT
  W1 -->|POST /synthesize| TTS
  W1 -->|POST /api/generate| LLM
  W2 -->|WS STT| STT
  W2 -->|Ollama| LLM
```

## Data flow (voicebot / IVR / VM)

```mermaid
sequenceDiagram
  participant Phone
  participant GW as sipgw_app
  participant PG as Postgres
  participant FS as WAV files
  participant W as miniai_worker
  participant AI as MiniAI STT/TTS/LLM

  Phone->>GW: SIP INVITE (IVR / VM / voicebot DID)
  Note over GW: Answer + play WAV or tone.<br/>No HTTP on this thread.
  GW->>FS: write bot-*-in.wav / vm-*.wav
  GW->>PG: INSERT pbx_bot_turn queued
  W->>PG: poll queued turns / prompt_text
  W->>AI: STT ws://:5400 then LLM :11434 then TTS :5410
  W->>FS: write ivr-main.wav / bot-*-out.wav
  W->>PG: prompt_path / status=ready
  GW->>FS: poll bot-*-out.wav then play
```

## Ports

| Service | Bind | Protocol |
|---|---|---|
| sipgw_app | 192.168.13.196:5060 | SIP UDP |
| RTP | 127.0.0.1 (gateway.ini `local_media_ip`) | RTP G.711 8 kHz |
| Postgres | 127.0.0.1:5432 | user `sipgw`, db `sipgw` |
| admin | 0.0.0.0:8080 | HTTP |
| STT | miniai.worktual.tech:5400 | WebSocket, PCM16LE mono 8 kHz |
| TTS | miniai.worktual.tech:5410 | HTTP `POST /synthesize` → audio/L16 8 kHz |
| LLM | miniai.worktual.tech:11434 | Ollama `POST /api/generate` |

## Layers (individual connection diagrams)

### L1 — SIP signaling

B2BUA = two dialogs. The far end never sees the phone’s Contact.

```mermaid
flowchart LR
  P[Phone 1001] -->|REGISTER| R[Registrar in sipgw_app]
  P -->|INVITE| B[B2BPair inbound]
  B -->|new INVITE| X[Phone 1002 or ITSP AIRTEL]
```

| From | To | What |
|---|---|---|
| Phone | Registrar | REGISTER / 200, AOR + `pbx_binding` |
| Phone | B2BPair inbound | INVITE `1002` or a DID on UDP `:5060` |
| B2BPair outbound | Peer | New Call-ID. 200 Contact is this gateway |
| Either leg | B2BPair | BYE, or REFER / `*2` blind transfer |

### L2 — RTP media

G.711 8 kHz. Same thread as SIP. MiniAI is not on this path.

```mermaid
flowchart LR
  U[Phone RTP] <-->|G.711| E[RTP relay]
  E --> A[MediaApps inject]
  A -->|WAV / tone / mix| U
  E --> M[3-way PCM mix]
  M --> U
```

`local_sip_ip=192.168.13.196` must differ from `local_media_ip=127.0.0.1`.

### L3 — PBX routing

First match in `ExtensionRouter` wins. Reads PbxStore cache (refresh 60s), not MiniAI.

```mermaid
flowchart TD
  I[INVITE user] --> R[ExtensionRouter]
  R -->|1001-1020| E[Registered contact]
  R -->|0 / 918041999800| V[IVR main]
  R -->|918041999801| Q[Queue support]
  R -->|918041999900| B[Voicebot demo-bot]
  R -->|no PBX match| INI[INI provider / application]
```

### L4 — Call applications

`MediaApps` owns the inbound `call_id` after answer.

```mermaid
flowchart LR
  C[Answered call] --> IVR[IVR_COLLECT DTMF]
  C --> VM[VM greet then record]
  C --> Q[MOH + hunt members]
  C --> BOT[PROMPT listen WAIT speak]
```

| App | In | Out |
|---|---|---|
| IVR | Loop `prompt_path` WAV or 350 Hz | Digit → `pbx_ivr_option` |
| VM | `vm-greet-{mailbox}.wav` | `pbx_voicemail_message` + WAV |
| Queue | MOH | Dial 1001/1002, overflow VM |
| Voicebot | `bot-greet.wav` then 5s listen | `pbx_bot_turn` + `bot-*-in.wav`; play `bot-*-out.wav` |

### L5 — Postgres

One DB, three clients. sipgw uses `exec_async` only.

```mermaid
flowchart LR
  GW[sipgw_app] --> PG[(sipgw DB :5432)]
  ADM[admin :8080] --> PG
  W[Python workers] --> PG
```

Hot tables: `pbx_did`, `pbx_ivr_menu`, `pbx_bot_turn`, `pbx_voicemail_message`, `pbx_cdr`, `pbx_webhook_event`, `pbx_gateway_settings`.

### L6 — MiniAI NLP

Only workers open these sockets. PCM16 8 kHz. No auth.

```mermaid
flowchart LR
  W[miniai_worker / vm_notify] -->|PCM16LE frames| STT[STT ws :5400]
  W -->|POST /synthesize JSON| TTS[TTS http :5410]
  W -->|POST /api/generate| LLM[Ollama :11434]
  W --> FS[WAV files]
  W --> PG[(Postgres)]
```

| Worker job | STT | TTS | LLM |
|---|---|---|---|
| Render IVR/VM/bot greetings | | yes | |
| Voicebot turn | in WAV | reply WAV | receptionist prompt |
| VM email | message WAV | | two-sentence summary |

### L7 — Admin and CRM

Browser never speaks SIP or MiniAI.

```mermaid
flowchart LR
  BR[Browser] --> ADM[FastAPI :8080]
  ADM --> PG[(Postgres)]
  GW[sipgw_app] -->|INSERT event| PG
  WH[crm_webhook.py] --> PG
  WH -->|POST JSON + HMAC| CRM[CRM HTTPS]
```

## Start

```bash
sudo mkdir -p /var/lib/sipgw/media /var/lib/sipgw/recordings
./sipgw_app gateway.ini
python3 workers/miniai_worker.py
python3 workers/vm_notify.py
python3 workers/crm_webhook.py   # optional
uvicorn admin.app:app --host 0.0.0.0 --port 8080   # optional
```

## SSH hardening (2026-10-12)

`deploy/ssh/00-nadhivox-hardening.conf` goes to `/etc/ssh/sshd_config.d/`. It sorts first, so its values win over the rest
of `sshd_config`. The settings: key-only logins, root only with a key, no password or keyboard-interactive (PAM)
prompts, `MaxAuthTries 3`, no X11 forwarding. Before this, root had a password and the cloud image still allowed
keyboard-interactive authentication through PAM, even with `PasswordAuthentication no`.

Apply it safely: keep an SSH session open, then `sshd -t && systemctl reload ssh`, then test a NEW key login before
closing that session. The previous configuration is saved in `/root/sshd-config-pre-hardening.tgz`.
