#!/usr/bin/env bash
# Install / update fail2ban on the mail host from this directory:  sudo ./install.sh
set -euo pipefail
cd "$(dirname "$0")"
command -v fail2ban-client >/dev/null || { apt-get update -qq; apt-get install -y -qq fail2ban; }
install -m 0644 jail.d/nadhivox-pbx.conf /etc/fail2ban/jail.d/nadhivox-pbx.conf
install -m 0644 filter.d/nadhivox-*.conf /etc/fail2ban/filter.d/
install -d /etc/systemd/system/fail2ban.service.d
install -m 0644 systemd/nadhivox.conf /etc/systemd/system/fail2ban.service.d/nadhivox.conf
# the package's own default (defaults-debian.conf) only enables sshd, which jail.d/nadhivox.conf also sets
systemctl daemon-reload
fail2ban-client -t >/dev/null
systemctl enable --now fail2ban
systemctl reload-or-restart fail2ban
sleep 2; fail2ban-client status
