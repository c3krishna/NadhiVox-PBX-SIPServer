#!/usr/bin/env python3
"""Render IVR/VM greetings via MiniAI TTS and run voicebot listen->LLM->TTS turns.

Run beside sipgw_app:
  python3 workers/miniai_worker.py
"""
from __future__ import print_function

import os
import re
import sys
import time
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import miniai_client

try:
    import psycopg2
    import psycopg2.extras
except ImportError:
    sys.stderr.write("miniai_worker: install psycopg2-binary\n")
    sys.exit(1)

CONN = os.environ.get(
    "SIPGW_DB",
    "host=127.0.0.1 port=5432 user=sipgw password=sipgwtest dbname=sipgw",
)
POLL = int(os.environ.get("MINIAI_POLL_SECONDS", "3"))
MEDIA = os.environ.get("SIPGW_MEDIA_DIR", "/var/lib/sipgw/media")

BOT_SYSTEM = (
    "You are a brief phone receptionist for Worktual. "
    "Answer in one or two short spoken sentences. No markdown."
)


def load_settings(cur):
    cur.execute(
        "SELECT stt_url, tts_url, llm_url, tts_voice, llm_model, media_dir "
        "FROM pbx_gateway_settings WHERE settings_id = 1"
    )
    row = cur.fetchone() or {}
    return {
        "stt": os.environ.get("STT_URL") or row.get("stt_url") or "ws://miniai.worktual.tech:5400",
        "tts": os.environ.get("TTS_URL") or row.get("tts_url") or "http://miniai.worktual.tech:5410",
        "llm": os.environ.get("LLM_URL") or row.get("llm_url") or "http://miniai.worktual.tech:11434",
        "voice": os.environ.get("TTS_VOICE") or row.get("tts_voice") or "af_heart",
        "model": os.environ.get("LLM_MODEL") or row.get("llm_model") or "qwen2.5:7b-instruct-q4_K_M",
        "media": row.get("media_dir") or MEDIA,
    }


def safe_id(s):
    return re.sub(r"[^A-Za-z0-9-]", "_", s or "x")[:120]


def write_wav(path, wav_bytes):
    if not wav_bytes:
        return False
    d = os.path.dirname(path)
    if d and not os.path.isdir(d):
        try:
            os.makedirs(d)
        except OSError:
            pass
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(wav_bytes)
    os.rename(tmp, path)
    return True


def render_prompts(cur, cfg):
    media = cfg["media"]
    if media and not os.path.isdir(media):
        try:
            os.makedirs(media)
        except OSError as e:
            print("mkdir media failed:", e, flush=True)
            return
    cur.execute(
        "SELECT menu_id, name, prompt_text, prompt_path FROM pbx_ivr_menu "
        "WHERE enabled AND prompt_text <> ''"
    )
    for row in cur.fetchall():
        want = os.path.join(media, "ivr-%s.wav" % safe_id(row["name"]))
        stale = (not row["prompt_path"] or not os.path.isfile(row["prompt_path"])
                 or os.path.getsize(row["prompt_path"]) < 44)
        if not stale and row["prompt_path"] == want:
            continue
        print("tts ivr", row["name"], flush=True)
        wav = miniai_client.tts_synthesize(
            cfg["tts"], row["prompt_text"], "ivr-" + row["name"], cfg["voice"])
        if write_wav(want, wav):
            cur.execute(
                "UPDATE pbx_ivr_menu SET prompt_path=%s WHERE menu_id=%s",
                (want, row["menu_id"]),
            )

    greet = "Please leave a message after the tone."
    cur.execute("SELECT mailbox, greeting_path FROM pbx_voicemail_box")
    for row in cur.fetchall():
        path = row["greeting_path"] or os.path.join(
            media, "vm-greet-%s.wav" % safe_id(row["mailbox"]))
        if os.path.isfile(path) and os.path.getsize(path) >= 44:
            if not row["greeting_path"]:
                cur.execute(
                    "UPDATE pbx_voicemail_box SET greeting_path=%s WHERE mailbox=%s",
                    (path, row["mailbox"]),
                )
            continue
        print("tts vm greet", row["mailbox"], flush=True)
        wav = miniai_client.tts_synthesize(
            cfg["tts"], greet, "vm-" + row["mailbox"], cfg["voice"])
        if write_wav(path, wav):
            cur.execute(
                "UPDATE pbx_voicemail_box SET greeting_path=%s WHERE mailbox=%s",
                (path, row["mailbox"]),
            )

    bot_greet = os.path.join(media, "bot-greet.wav")
    if not os.path.isfile(bot_greet) or os.path.getsize(bot_greet) < 44:
        wav = miniai_client.tts_synthesize(
            cfg["tts"], "Hello, how can I help you?", "bot-greet", cfg["voice"])
        write_wav(bot_greet, wav)


def process_bot_turns(cur, cfg):
    cur.execute(
        "SELECT turn_id, call_id, audio_path, reply_path FROM pbx_bot_turn "
        "WHERE status = 'queued' ORDER BY turn_id LIMIT 4"
    )
    rows = list(cur.fetchall())
    for row in rows:
        audio = row["audio_path"]
        reply = row["reply_path"] or os.path.join(
            cfg["media"], "bot-%s-out.wav" % safe_id(row["call_id"]))
        text = miniai_client.stt_transcribe_wav(cfg["stt"], audio)
        reply_text = ""
        if text:
            prompt = BOT_SYSTEM + "\nCaller said: " + text + "\nReply:"
            reply_text = miniai_client.llm_complete(cfg["llm"], prompt, cfg["model"])
        if not reply_text:
            reply_text = "Sorry, I did not catch that. Goodbye."
        tts_rate = 8000
        try:
            with wave.open(audio, "rb") as wf:
                tts_rate = 16000 if wf.getframerate() >= 16000 else 8000
        except Exception:
            tts_rate = 8000
        wav = miniai_client.tts_synthesize(
            cfg["tts"], reply_text, "bot-" + row["call_id"], cfg["voice"],
            sample_rate=tts_rate)
        ok = write_wav(reply, wav)
        cur.execute(
            "UPDATE pbx_bot_turn SET transcript=%s, reply_text=%s, reply_path=%s, "
            "status=%s WHERE turn_id=%s",
            (text, reply_text, reply, "ready" if ok else "failed", row["turn_id"]),
        )
        print("bot turn", row["turn_id"], "stt=", bool(text), "tts=", ok, flush=True)


def loop():
    while True:
        try:
            with psycopg2.connect(CONN) as c:
                with c.cursor(cursor_factory=psycopg2.extras.RealDictCursor) as cur:
                    cfg = load_settings(cur)
                    render_prompts(cur, cfg)
                    process_bot_turns(cur, cfg)
                    c.commit()
        except Exception as e:
            print("miniai_worker error:", e, flush=True)
        time.sleep(POLL)


if __name__ == "__main__":
    print("miniai_worker polling every %ss" % POLL, flush=True)
    loop()
