#!/usr/bin/env python3
"""MiniAI client: STT WebSocket (PCM16), TTS HTTP L16, Ollama LLM.

STT: ws://miniai.worktual.tech:5400  binary PCM16LE mono 8/16 kHz
     -> JSON {type,text}. 16 kHz is sent for G.722 HD captures.
TTS: POST http://miniai.worktual.tech:5410/synthesize
     {"session_id","text","voice","sample_rate"} -> audio/L16 or WAV
LLM: POST http://miniai.worktual.tech:11434/api/generate  (Ollama)
"""
from __future__ import print_function

import base64
import hashlib
import json
import os
import socket
import struct
import time
import urllib.error
import urllib.request
import wave


def parse_ws_url(url):
    u = url.strip()
    if u.startswith("ws://"):
        u = u[5:]
    elif u.startswith("wss://"):
        raise ValueError("wss not supported in this client")
    path = "/"
    if "/" in u:
        hostport, path = u.split("/", 1)
        path = "/" + path
    else:
        hostport = u
    if ":" in hostport:
        host, port = hostport.rsplit(":", 1)
        port = int(port)
    else:
        host, port = hostport, 80
    return host, port, path or "/"


def _ws_handshake(host, port, path, timeout=20):
    sock = socket.create_connection((host, port), timeout=timeout)
    key = base64.b64encode(os.urandom(16)).decode("ascii")
    req = (
        "GET %s HTTP/1.1\r\n"
        "Host: %s:%d\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: %s\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "\r\n" % (path, host, port, key)
    )
    sock.sendall(req.encode("ascii"))
    buf = b""
    while b"\r\n\r\n" not in buf:
        chunk = sock.recv(4096)
        if not chunk:
            sock.close()
            raise IOError("STT handshake closed")
        buf += chunk
    head = buf.split(b"\r\n\r\n", 1)[0].decode("utf-8", "replace")
    if " 101 " not in head.split("\r\n", 1)[0]:
        sock.close()
        raise IOError("STT handshake rejected: %s" % head.split("\r\n", 1)[0])
    return sock


def _ws_send(sock, payload, opcode=2):
    mask = os.urandom(4)
    n = len(payload)
    hdr = bytearray()
    hdr.append(0x80 | (opcode & 0x0F))
    if n < 126:
        hdr.append(0x80 | n)
    elif n < 65536:
        hdr.append(0x80 | 126)
        hdr.extend(struct.pack("!H", n))
    else:
        hdr.append(0x80 | 127)
        hdr.extend(struct.pack("!Q", n))
    hdr.extend(mask)
    masked = bytearray(n)
    for i in range(n):
        masked[i] = payload[i] ^ mask[i % 4]
    sock.sendall(bytes(hdr) + bytes(masked))


def _ws_recv(sock, timeout=8.0):
    sock.settimeout(timeout)
    def readn(n):
        out = b""
        while len(out) < n:
            c = sock.recv(n - len(out))
            if not c:
                raise IOError("STT socket closed")
            out += c
        return out
    b0 = readn(2)
    opcode = b0[0] & 0x0F
    masked = (b0[1] & 0x80) != 0
    n = b0[1] & 0x7F
    if n == 126:
        n = struct.unpack("!H", readn(2))[0]
    elif n == 127:
        n = struct.unpack("!Q", readn(8))[0]
    mask = readn(4) if masked else b""
    data = bytearray(readn(n))
    if masked:
        for i in range(n):
            data[i] ^= mask[i % 4]
    if opcode == 0x8:
        return 0x8, b""
    return opcode, bytes(data)


def wav_pcm16_mono(path):
    """Return (pcm16le_mono, sample_rate). Keeps 16 kHz for HD; does not
    force-decimate G.722 captures down to 8 kHz."""
    with wave.open(path, "rb") as wf:
        ch = wf.getnchannels()
        sw = wf.getsampwidth()
        rate = wf.getframerate()
        raw = wf.readframes(wf.getnframes())
    if sw != 2:
        return b"", 0
    if ch == 2:
        import array
        s = array.array("h")
        s.frombytes(raw)
        mono = array.array("h")
        for i in range(0, len(s) - 1, 2):
            mono.append(int((s[i] + s[i + 1]) / 2))
        raw = mono.tobytes()
    if rate <= 0:
        rate = 8000
    elif rate not in (8000, 16000):
        target = 16000 if rate >= 16000 else 8000
        if rate % target == 0:
            step = rate // target
            import array
            s = array.array("h")
            s.frombytes(raw)
            raw = array.array("h", s[::step]).tobytes()
            rate = target
    return raw, rate


def stt_transcribe_wav(ws_url, wav_path, timeout=25):
    """Send native-rate PCM16 frames (8 or 16 kHz), return final transcripts."""
    if not ws_url or not wav_path or not os.path.isfile(wav_path):
        return ""
    pcm, rate = wav_pcm16_mono(wav_path)
    if len(pcm) < 800:
        return ""
    host, port, path = parse_ws_url(ws_url)
    sock = _ws_handshake(host, port, path, timeout=timeout)
    finals = []
    try:
        try:
            _ws_send(sock, json.dumps({
                "type": "start",
                "sample_rate": int(rate),
            }).encode("utf-8"), opcode=1)
        except Exception:
            pass
        # 20 ms frames: 320 bytes @ 8 kHz, 640 bytes @ 16 kHz
        frame = 640 if rate >= 16000 else 320
        for i in range(0, len(pcm), frame):
            _ws_send(sock, pcm[i:i + frame], opcode=2)
        time.sleep(0.8)
        _ws_send(sock, json.dumps({"type": "close"}).encode("utf-8"), opcode=1)
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                op, data = _ws_recv(sock, timeout=max(0.2, deadline - time.time()))
            except (socket.timeout, IOError):
                break
            if op == 0x8:
                break
            if op != 1:
                continue
            try:
                obj = json.loads(data.decode("utf-8"))
            except ValueError:
                continue
            if obj.get("type") == "final" and obj.get("text"):
                finals.append(obj["text"].strip())
    finally:
        try:
            sock.close()
        except Exception:
            pass
    return " ".join(finals).strip()


def pcm16_to_wav_bytes(pcm, rate=8000):
    import io
    buf = io.BytesIO()
    with wave.open(buf, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(rate)
        wf.writeframes(pcm)
    return buf.getvalue()


def tts_synthesize(tts_url, text, session_id="sipgw", voice="af_heart",
                   sample_rate=16000):
    if not tts_url or not (text or "").strip():
        return b""
    base = tts_url.rstrip("/")
    want = 16000 if int(sample_rate or 0) >= 16000 else 8000
    body = json.dumps({
        "session_id": session_id,
        "text": text.strip(),
        "voice": voice or "af_heart",
        "sample_rate": want,
    }).encode("utf-8")
    req = urllib.request.Request(base + "/synthesize", data=body, method="POST")
    req.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            pcm = r.read()
    except (urllib.error.URLError, OSError) as e:
        print("tts failed:", e, flush=True)
        return b""
    if not pcm:
        return b""
    if pcm[:4] == b"RIFF":
        return pcm
    return pcm16_to_wav_bytes(pcm, want)


def llm_complete(llm_url, prompt, model="qwen2.5:7b-instruct-q4_K_M"):
    if not llm_url or not (prompt or "").strip():
        return ""
    base = llm_url.rstrip("/")

    def generate(m):
        payload = json.dumps({
            "model": m or "qwen2.5:7b-instruct-q4_K_M",
            "prompt": prompt,
            "stream": False,
        }).encode("utf-8")
        req = urllib.request.Request(base + "/api/generate", data=payload, method="POST")
        req.add_header("Content-Type", "application/json")
        with urllib.request.urlopen(req, timeout=90) as r:
            raw = r.read().decode("utf-8", "replace")
        obj = json.loads(raw)
        return (obj.get("response") or obj.get("text") or "").strip()

    try:
        text = generate(model)
        if text:
            return text
    except Exception as e:
        print("llm failed:", e, flush=True)
    try:
        with urllib.request.urlopen(base + "/api/tags", timeout=10) as r:
            models = json.loads(r.read().decode("utf-8")).get("models") or []
        name = models[0].get("name") if models else ""
        if name and name != model:
            print("llm fallback model=", name, flush=True)
            return generate(name)
    except Exception as e:
        print("llm fallback failed:", e, flush=True)
    return ""
