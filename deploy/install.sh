#!/usr/bin/env bash
# Install / update the NadhiVox PBX on this host:   cd /opt/nadhivox-pbx/deploy && sudo ./install.sh
#   - packages: Docker + compose, nginx, certbot, gettext (envsubst)
#   - .env (0600): secrets generated once on this host; PRIVATE_IP from the default route, PUBLIC_IP must be set
#   - gateway.ini (0600) rendered from gateway.ini.template; nginx site + Let's Encrypt certificate (webroot)
#   - docker compose up (images: loaded with `docker load` or built here)
set -euo pipefail
cd "$(dirname "$0")"
need=(); for b in docker nginx certbot envsubst; do command -v $b >/dev/null || need+=($b); done
docker compose version >/dev/null 2>&1 || need+=(compose)
if ((${#need[@]})); then
  apt-get update -qq
  apt-get install -y -qq docker.io docker-compose-v2 nginx certbot gettext-base >/dev/null
  systemctl enable --now docker >/dev/null
fi

if [ ! -f .env ]; then
  # umask only for the secret file (a global umask 077 made the ACME webroot unreadable for nginx -> 403)
  ( umask 077; cat > .env <<ENV
PBX_HOSTNAME=${PBX_HOSTNAME:-pbx.nadhivox.in}
SIP_DOMAIN=${SIP_DOMAIN:-nadhivox.in}
PUBLIC_IP=${PUBLIC_IP:?set PUBLIC_IP (the Elastic IP) for the first install}
PRIVATE_IP=$(ip -4 route get 1.1.1.1 | sed -n 's/.* src \([0-9.]*\).*/\1/p')
CAPACITY=${CAPACITY:-200}
IMAGE_TAG=${IMAGE_TAG:-dev}
DB_PASSWORD=$(openssl rand -hex 24)
ADMIN_TOKEN=$(openssl rand -hex 32)
ACME_EMAIL=${ACME_EMAIL:-postmaster@nadhivox.in}
ENV
  )
  echo "wrote .env (secrets generated here, never printed)"
fi
set -a; . ./.env; set +a
[ -z "${IMAGE_TAG_OVERRIDE:-}" ] || { sed -i "s/^IMAGE_TAG=.*/IMAGE_TAG=$IMAGE_TAG_OVERRIDE/" .env; IMAGE_TAG=$IMAGE_TAG_OVERRIDE; }

( umask 077; envsubst '$DB_PASSWORD $PRIVATE_IP $PUBLIC_IP $CAPACITY $PBX_HOSTNAME' < gateway.ini.template > gateway.ini )
# the sipgw container reads it as root; keep it private on the host
chmod 600 gateway.ini

# nginx: HTTP (ACME) first, certificate, then the full site
install -d -m 0755 /var/www/certbot
site=/etc/nginx/sites-available/$PBX_HOSTNAME.conf
if [ ! -s /etc/letsencrypt/live/$PBX_HOSTNAME/fullchain.pem ]; then
  # only the port-80 server block until the certificate exists
  envsubst '$PBX_HOSTNAME' < nginx/pbx.conf.template | awk '/^server \{/{n++} n==1{print} n==1 && /^\}/{exit}' > "$site"
  ln -sf "$site" /etc/nginx/sites-enabled/; rm -f /etc/nginx/sites-enabled/default
  nginx -t -q && systemctl reload nginx
  certbot certonly --webroot -w /var/www/certbot -d "$PBX_HOSTNAME" --non-interactive --agree-tos -m "$ACME_EMAIL" --no-eff-email
fi
envsubst '$PBX_HOSTNAME' < nginx/pbx.conf.template > "$site"
ln -sf "$site" /etc/nginx/sites-enabled/; rm -f /etc/nginx/sites-enabled/default
nginx -t -q && systemctl reload nginx
# reload nginx when the certificate renews
install -d /etc/letsencrypt/renewal-hooks/deploy
printf '#!/bin/sh\nsystemctl reload nginx\n' > /etc/letsencrypt/renewal-hooks/deploy/reload-nginx.sh
chmod 755 /etc/letsencrypt/renewal-hooks/deploy/reload-nginx.sh

docker compose up -d --no-build 2>/dev/null || docker compose up -d --build
sleep 5
docker compose ps
