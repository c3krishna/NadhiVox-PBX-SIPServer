#!/bin/sh
# The WSS listener (127.0.0.1:8089, behind nginx) and DTLS-SRTP need a certificate. Browsers see nginx's public
# certificate for WSS; the DTLS one is only pinned by fingerprint in the SDP, so a self-signed pair is enough.
set -eu
C=/etc/sipgw/certs
if [ ! -s "$C/fullchain.pem" ] || [ ! -s "$C/privkey.pem" ]; then
  openssl req -x509 -newkey rsa:2048 -nodes -days 3650 -subj "/CN=${SIPGW_CERT_CN:-sipgw}" \
    -keyout "$C/privkey.pem" -out "$C/fullchain.pem" 2>/dev/null
  chmod 600 "$C/privkey.pem"
fi
exec /usr/local/bin/sipgw_app /etc/sipgw/gateway.ini "$@"
