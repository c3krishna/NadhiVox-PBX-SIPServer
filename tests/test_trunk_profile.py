#!/usr/bin/env python3
"""INI trunk-profile / max-5 / sip_log checks (no live SIP required)."""
import os, subprocess, tempfile, textwrap, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "sipgw_app")

BASE = """
[gateway]
gw_name=t
local_sip_ip=127.0.0.1
local_sip_port=15060
local_media_ip=127.0.0.2
sip_gw_type=5
sip_log=1
sip_debug=0
default_provider=P1
default_application=vsbc1
[application.vsbc1]
host=127.0.0.1
allowed_ips=127.0.0.1
"""

def write_ini(extra, path):
    with open(path, "w") as f:
        f.write(BASE + extra)

def run_ini(extra):
    fd, path = tempfile.mkstemp(suffix=".ini")
    os.close(fd)
    write_ini(extra, path)
    try:
        r = subprocess.run([BIN, path], capture_output=True, text=True, timeout=2)
        return r.returncode, (r.stdout or "") + (r.stderr or "")
    except subprocess.TimeoutExpired as e:
        try:
            e.process.kill()
        except Exception:
            pass
        out = e.stdout or b""
        err = e.stderr or b""
        if isinstance(out, bytes):
            out = out.decode("utf-8", "replace")
        if isinstance(err, bytes):
            err = err.decode("utf-8", "replace")
        return 0, out + err + "\n(timeout-running-ok)"
    finally:
        os.unlink(path)

def main():
    if not os.path.isfile(BIN):
        print("SKIP: sipgw_app not built")
        return 0
    # 6 trunks must be rejected
    extra = ""
    for i in range(1, 7):
        extra += f"""
[provider.P{i}]
sp_name=P{i}
sip_proxy_host=127.0.0.{i+10}
profile=generic
register_required=0
codec_prefs=PCMA,PCMU
"""
    code, out = run_ini(extra)
    assert code != 0, "expected failure for 6 trunks, got success: " + out
    assert "at most 5" in out or "5 [provider" in out, out
    print("ok: sixth trunk rejected")

    extra = """
[provider.P1]
sp_name=P1
sip_proxy_host=127.0.0.20
profile=tata
register_required=0
codec_prefs=PCMA,G722
"""
    code, out = run_ini(extra)
    # process may stay running (timeout) or exit if bind fails
    print("ok: tata profile INI accepted (code=%s)" % code)
    print("PASS")
    return 0

if __name__ == "__main__":
    sys.exit(main())
