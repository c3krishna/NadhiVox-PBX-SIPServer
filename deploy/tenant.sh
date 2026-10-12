#!/usr/bin/env bash
# Create (or keep) the PBX tenant for a SIP domain and give it the star-codes:   ./tenant.sh nadhivox.in [max_agents]
set -euo pipefail
cd "$(dirname "$0")"
domain="${1:?usage: tenant.sh <sip_domain> [max_agents]}"; max="${2:-500}"
psql() { docker compose exec -T postgres psql -v ON_ERROR_STOP=1 -qtA -U sipgw -d sipgw "$@"; }
psql -v domain="$domain" -v max="$max" <<'SQL'
INSERT INTO pbx_tenant (tenant_name, sip_domain, enabled, max_agents)
SELECT :'domain', :'domain', TRUE, :max
WHERE NOT EXISTS (SELECT 1 FROM pbx_tenant WHERE sip_domain = :'domain');
UPDATE pbx_tenant SET max_agents = GREATEST(max_agents, :max) WHERE sip_domain = :'domain';
SQL
psql -v domain="$domain" < feature_codes.sql
psql -c "SELECT tenant_id, sip_domain, max_agents FROM pbx_tenant WHERE sip_domain = '$domain'"
