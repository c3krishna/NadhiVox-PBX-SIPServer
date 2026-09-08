# SIPGW-B2BUA message call flows

All signaling is UDP SIP on `192.168.13.196:5060` unless noted. The gateway is a
B2BUA: outbound INVITE uses a **new Call-ID**. Audio is RTP G.711 8 kHz on a
separate pair of sockets.

## 1. REGISTER (desk phone)

```mermaid
sequenceDiagram
  participant P as Phone 1001
  participant GW as sipgw_app Registrar
  participant PG as Postgres

  P->>GW: REGISTER sip:worktual.tech
  GW-->>P: 401 Unauthorized (WWW-Authenticate)
  P->>GW: REGISTER + Authorization (digest HA1)
  GW-->>P: 200 OK Contact;expires=… Allow-Events: message-summary
  GW->>PG: upsert pbx_binding (async)
```

- Username = extension, password = `secret1001` (lab seed).
- Contact used for routing is the **observed source** when `nat_use_source_addr` is true.
- OPTIONS qualify (default 30 s) keeps NAT pinholes open.

## 2. Extension to extension (1001 → 1002)

```mermaid
sequenceDiagram
  participant A as Phone 1001
  participant GW as sipgw_app B2BUA
  participant B as Phone 1002

  A->>GW: INVITE sip:1002@worktual.tech
  GW->>GW: ExtensionRouter → registered contact of 1002
  GW->>B: INVITE (new Call-ID, Contact = gateway)
  B-->>GW: 180 Ringing
  GW-->>A: 180 Ringing
  B-->>GW: 200 OK (SDP)
  GW-->>A: 200 OK (Contact = this GW, SDP = local_sip_ip)
  A->>GW: ACK
  GW->>B: ACK
  A<-->GW: RTP
  GW<-->B: RTP
  A->>GW: BYE
  GW->>B: BYE
  GW->>GW: CDR end (async)
```

If either party has `record_calls`, MediaApps writes a stereo WAV and inserts
`pbx_recording` / `recording.ready` webhook on hangup.

## 3. Call forward always (CFU)

Set from admin **Save DND / record / forwarding** or from the phone (`*721003`).

```mermaid
sequenceDiagram
  participant A as Phone 1001
  participant GW as sipgw_app
  participant B as Phone 1002
  participant C as Phone 1003

  Note over B: 1002 CFU = 1003
  A->>GW: INVITE 1002
  GW->>GW: CFU → skip ringing 1002
  GW->>C: INVITE 1003
  C-->>GW: 200 OK
  GW-->>A: 200 OK
```

DND uses the busy-forward target. CFNA fires after `no_answer_seconds` (default 20).
CFB fires on 486/600/603. Unreachable uses `cf_unreachable` when there is no binding
or a non-busy 4xx–6xx.

## 4. Feature code (DND on)

```mermaid
sequenceDiagram
  participant P as Phone 1001
  participant GW as sipgw_app
  participant PG as Postgres

  P->>GW: INVITE sip:*78@worktual.tech
  GW->>GW: RouteResult FEATURE dnd_on
  GW->>GW: PbxStore.patch_dnd(1001, true)
  GW->>PG: UPDATE pbx_extension SET dnd=TRUE (async)
  GW-->>P: 200 OK
  GW->>P: RTP confirm tone ~0.8s (880 Hz)
  GW->>P: BYE
```

CFU/CFB/CFNA with no dest in the URI (`INVITE *72`) answers with a collect tone
(520 Hz). Digits then `#` (or four digits) apply the target and play the confirm
tone. RFC 2833 and SIP INFO (`Signal=`) both work.

## 5. Auto-attendant (IVR)

Dial `0` or DID `918041999800`. Seeded menu `main`: 1→1001, 2→1002, 3→VM 1003, 0→1001.

```mermaid
sequenceDiagram
  participant P as Phone / PSTN
  participant GW as sipgw_app MediaApps
  participant T as Phone 1001

  P->>GW: INVITE 0 / 918041999800
  GW-->>P: 200 OK
  GW->>P: loop prompt WAV or 350 Hz
  P->>GW: RTP telephone-event digit 1
  GW->>GW: pbx_ivr_option 1 → extension 1001
  GW->>T: INVITE 1001
```

Prompt WAV is rendered by `miniai_worker.py` from `prompt_text` — never by the SIP thread.

## 6. Voicemail leave + MWI

```mermaid
sequenceDiagram
  participant A as Caller
  participant GW as sipgw_app
  participant B as Phone 1001
  participant PG as Postgres
  participant W as vm_notify.py

  A->>GW: INVITE 1001 (busy / no answer → VM)
  GW-->>A: 200 OK
  GW->>A: greet WAV / tone then record
  A->>GW: BYE
  GW->>PG: INSERT pbx_voicemail_message
  GW->>B: NOTIFY message-summary (in-dialog if SUBSCRIBE, else unsolicited)
  W->>PG: poll new message
  W->>W: optional STT + LLM summary + SMTP
```

Retrieve: dial `*97`, `97`, or `5000`. PIN default = mailbox number. `#` skip, `*` delete.

## 7. Blind transfer (`*2` or REFER)

```mermaid
sequenceDiagram
  participant A as 1001
  participant GW as sipgw_app
  participant B as 1002
  participant C as 1003

  Note over A,B: answered call
  A->>GW: DTMF *2 then 1003 #
  GW->>B: BYE (or hold depending on path)
  GW->>C: INVITE 1003
  C-->>GW: 200
  GW-->>A: still connected to C via B2B re-pair
```

Phone-native REFER without Replaces is the same blind path. Attended: phone REFER
with Replaces, or `*4`+ext+`#` consult, `*5` complete, `*6` cancel.

## 8. Three-way mix (`*3`)

Cap is **3** legs. Hairpin is disabled; MediaApps mixes PCM and injects.

```mermaid
sequenceDiagram
  participant A as 1001
  participant GW as MediaApps mix
  participant B as 1002
  participant C as 1003

  Note over A,B: answered
  A->>GW: DTMF *3 1003 #
  GW->>C: INVITE
  C-->>GW: 200
  GW->>A: mixed RTP
  GW->>B: mixed RTP
  GW->>C: mixed RTP
```

## 9. Voicebot (workers, not the SIP thread)

```mermaid
sequenceDiagram
  participant P as Phone
  participant GW as sipgw_app
  participant FS as WAV files
  participant PG as Postgres
  participant W as miniai_worker
  participant AI as MiniAI STT/TTS/LLM

  P->>GW: INVITE voicebot DID
  GW-->>P: 200 OK
  GW->>P: greet WAV
  GW->>FS: bot-*-in.wav
  GW->>PG: INSERT pbx_bot_turn queued
  W->>PG: poll queued
  W->>AI: STT then LLM then TTS
  W->>FS: bot-*-out.wav
  W->>PG: status ready
  GW->>FS: poll out WAV
  GW->>P: play reply
```

## 10. PSTN via INI provider

A registered extension dialling a number that is not an extension/DID/feature
falls through to `[route.to_airtel]` (`match=*`, `target=AIRTEL`). CLI is
`outbound_cli` or the extension number.

```mermaid
sequenceDiagram
  participant P as 1001
  participant GW as sipgw_app
  participant SP as AIRTEL 192.168.12.166

  P->>GW: INVITE sip:91…@worktual.tech
  GW->>SP: INVITE (new Call-ID)
  SP-->>GW: 200 OK
  GW-->>P: 200 OK
```

Inbound DID from the ITSP that is **not** in `pbx_did` uses INI `[route.did_*]`
to an application peer, or the default application.
