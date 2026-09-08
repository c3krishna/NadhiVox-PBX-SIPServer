# Feature codes (handset)

Dial from a **registered extension**. Dest may be in the URI (`*721002`) or
collected after answer (digits then `#`). A short confirm tone plays, then hangup.

## Setup codes (new call)

| Code | Action |
|---|---|
| `*78` | DND on |
| `*79` | DND off |
| `*72` + dest | Call forward always (CFU) |
| `*73` | CFU off |
| `*90` + dest | Call forward busy (CFB) |
| `*91` | CFB off |
| `*92` + dest | Call forward no answer (CFNA) |
| `*93` | CFNA off |
| `*70` | Always-record on for this extension |
| `*71` | Always-record off |
| `*97` / `97` / `5000` | Voicemail retrieve (PIN = mailbox unless changed) |

During VM retrieve: `#` skip, `*` delete. `#` is also used to skip the PIN if the
box is configured that way.

## In-call DTMF (answered call)

| Code | Action |
|---|---|
| `*1` | Toggle recording on this call |
| `*2` + dest + `#` | Blind transfer |
| `*3` + dest + `#` | Invite into 3-way mix (max 3 parties) |
| `*4` + dest + `#` | Attended / consult |
| `*5` | Complete attended transfer |
| `*6` | Cancel attended transfer |

Digits may arrive as RTP telephone-event (RFC 2833) or SIP INFO `Signal=`.
Four dest digits complete without `#`.

Phone-native **REFER** is also supported (blind, or attended with `Replaces`).

The same DND / CF / record flags can be set in admin **Agents** without star-codes.
