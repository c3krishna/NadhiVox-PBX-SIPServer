#!/usr/bin/env bash
# PBX admin sign-in + tenant isolation tests against a throw-away PostgreSQL 16 (Docker):  tests/run_admin_tests.sh
set -euo pipefail
cd "$(dirname "$0")/.."
NET=pbxadmintest-$$
cleanup() { docker rm -f "$NET-pg" >/dev/null 2>&1 || true; docker network rm "$NET" >/dev/null 2>&1 || true; }
trap cleanup EXIT
docker network create "$NET" >/dev/null
args=()
i=1
for f in pbx_schema pbx_ivr pbx_features pbx_notify pbx_webhooks pbx_miniai; do
  args+=(-v "$PWD/db/$f.sql:/docker-entrypoint-initdb.d/0${i}_$f.sql:ro"); i=$((i+1))
done
docker run -d --name "$NET-pg" --network "$NET" -e POSTGRES_DB=sipgw -e POSTGRES_USER=sipgw -e POSTGRES_PASSWORD=admintest "${args[@]}" postgres:16-alpine >/dev/null
for _ in $(seq 1 60); do docker exec "$NET-pg" pg_isready -q -U sipgw -d sipgw 2>/dev/null && docker exec "$NET-pg" psql -qtAU sipgw -d sipgw -c "select 1 from pbx_webhook_event limit 1" >/dev/null 2>&1 && break; sleep 1; done
docker run --rm --network "$NET" -v "$PWD":/src:ro -e "SIPGW_DB=host=$NET-pg port=5432 user=sipgw password=admintest dbname=sipgw" \
  -w /work python:3.12-slim sh -ec 'cp -r /src/admin /src/db /work/ && pip install -q --no-cache-dir -r admin/requirements-dev.txt 2>/dev/null && python -m pytest -q -p no:cacheprovider admin/tests'
