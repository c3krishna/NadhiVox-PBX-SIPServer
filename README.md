# SIPGW — Multi-peer SIP B2BUA (Provider ↔ Applications / SBCs)

**No MySQL. No Asterisk/Kamailio. No UNS UDP.**  
One process, **one thread**, many concurrent calls.

## Topology

```
 Provider A ─┐                      ┌─ App / virtual SBC 1
 Provider B ─┼── SIP+RTP ─► SIPGW ──┼─ App / virtual SBC 2
             │     (B2BUA)          └─ Custom SIPGW / app N
```

Routing picks the peer from **called DID/prefix** (`[route.*]`) and
identifies app-originated calls by **source IP** (`allowed_ips`).

## Threading model (important)

| | |
|--|--|
| **Model** | **Single-threaded** event loop (`nitro` / Boost.Asio `io_context`) |
| **Threads** | One OS thread runs `io->run()` |
| **Concurrency** | Many simultaneous SIP/RTP/WSS sessions via **non-blocking async I/O** |
| **Not** | One thread per call / worker thread pool |

What shares that one thread:

- SIP/UDP signaling  
- RTP relay sockets  
- Outbound REGISTER timers  
- Optional WSS / WebRTC  

**Why this saves resources:** no per-call thread stack, no lock contention between
call legs, simpler B2BUA state. Capacity is limited by CPU/packets on that
thread (`capacity` in INI), not by thread count.

**When to go multi-process:** very high CPS — run multiple SIPGW instances
behind a load balancer / separate IPs, not threads inside one process.

## Build / run

```bash
./build_app.sh
./sipgw_app gateway.ini
```

## Multi application endpoints

```ini
[application.vsbc1]
host=10.0.53.50
port=5060
allowed_ips=10.0.53.50
priority=10

[application.vsbc2]
host=10.0.53.60
allowed_ips=10.0.53.60

[route.did_vsbc1]
match=9180411*              # prefix (or exact DID)
target_kind=application
target=vsbc1
priority=10

[route.to_provider]
match=*
target_kind=provider
target=AIRTEL
priority=100

[gateway]
default_application=vsbc1
default_provider=AIRTEL
```

### How a call is routed

1. **INVITE from provider** → `select_route(called, application)` → dial that app/SBC  
2. **INVITE from an `allowed_ips` of any app** → `select_route(called, provider)` → dial that ITSP  
3. Match order: **exact DID > longer prefix > `*`**, then lower `priority`  
4. If no route: use `default_application` / `default_provider`

Legacy single `[application]` section still works (loaded as one peer).

## Config sections

| Section | Purpose |
|---------|---------|
| `[gateway]` | Local IPs, capacity, defaults |
| `[provider.NAME]` | ITSP trunks (REGISTER each) |
| `[application.NAME]` or `[sbc.NAME]` | App / virtual SBC / custom SIPGW |
| `[route.NAME]` | DID/prefix → application or provider |
| `[account.*]` / `[webrtc]` | Optional registrar + browser |

## Removed

- `uns_udp_ip`, `uns_udp_port`, `control_port` (UNS UDP control plane)
