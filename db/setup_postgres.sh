#!/bin/bash
# Create role/database sipgw, import PBX schema, seed registerable extensions.
# Usage:
#   ./db/setup_postgres.sh
#   sudo -u postgres ./db/setup_postgres.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DB_USER="${SIPGW_DB_USER:-sipgw}"
DB_PASS="${SIPGW_DB_PASS:-sipgwtest}"
DB_NAME="${SIPGW_DB_NAME:-sipgw}"

run_as_superuser() {
    local sql="$1"
    local db="${2:-postgres}"
    if command -v sudo >/dev/null 2>&1 && sudo -n -u postgres true 2>/dev/null; then
        sudo -u postgres psql -v ON_ERROR_STOP=1 -d "$db" -c "$sql"
        return
    fi
    if id postgres >/dev/null 2>&1 && [ "$(id -u)" -eq "$(id -u postgres 2>/dev/null || echo -1)" ]; then
        psql -v ON_ERROR_STOP=1 -d "$db" -c "$sql"
        return
    fi
    if command -v docker >/dev/null 2>&1 && [ -S /var/run/postgresql/.s.PGSQL.5432 ]; then
        local pg_uid pg_gid
        pg_uid="$(id -u postgres)"
        pg_gid="$(id -g postgres)"
        docker run --rm -i \
            -v /var/run/postgresql:/var/run/postgresql \
            --user "${pg_uid}:${pg_gid}" \
            postgres:16 \
            psql -h /var/run/postgresql -U postgres -d "$db" -v ON_ERROR_STOP=1 -c "$sql"
        return
    fi
    echo "Need postgres superuser (sudo -u postgres) or Docker to create the role." >&2
    exit 1
}

run_as_superuser_file() {
    local db="$1" file="$2"
    if command -v sudo >/dev/null 2>&1 && sudo -n -u postgres true 2>/dev/null; then
        sudo -u postgres psql -v ON_ERROR_STOP=1 -d "$db" -f "$file"
        return
    fi
    if id postgres >/dev/null 2>&1 && [ "$(id -u)" -eq "$(id -u postgres 2>/dev/null || echo -1)" ]; then
        psql -v ON_ERROR_STOP=1 -d "$db" -f "$file"
        return
    fi
    if command -v docker >/dev/null 2>&1 && [ -S /var/run/postgresql/.s.PGSQL.5432 ]; then
        local pg_uid pg_gid
        pg_uid="$(id -u postgres)"
        pg_gid="$(id -g postgres)"
        docker run --rm -i \
            -v /var/run/postgresql:/var/run/postgresql \
            -v "$ROOT/db":/db:ro \
            --user "${pg_uid}:${pg_gid}" \
            postgres:16 \
            psql -h /var/run/postgresql -U postgres -d "$db" -v ON_ERROR_STOP=1 \
            -f "/db/$(basename "$file")"
        return
    fi
    PGPASSWORD="$DB_PASS" psql -h 127.0.0.1 -U "$DB_USER" -d "$db" -v ON_ERROR_STOP=1 -f "$file"
}

echo "Creating role ${DB_USER} and database ${DB_NAME}..."
run_as_superuser "
DO \$\$
BEGIN
  IF NOT EXISTS (SELECT FROM pg_catalog.pg_roles WHERE rolname = '${DB_USER}') THEN
    CREATE ROLE ${DB_USER} LOGIN PASSWORD '${DB_PASS}';
  ELSE
    ALTER ROLE ${DB_USER} WITH LOGIN PASSWORD '${DB_PASS}';
  END IF;
END
\$\$;
"
if ! PGPASSWORD="$DB_PASS" psql -h 127.0.0.1 -U "$DB_USER" -d "$DB_NAME" -c 'SELECT 1' >/dev/null 2>&1; then
    run_as_superuser "CREATE DATABASE ${DB_NAME} OWNER ${DB_USER};"
fi
run_as_superuser "GRANT ALL PRIVILEGES ON DATABASE ${DB_NAME} TO ${DB_USER};"

echo "Importing schema..."
run_as_superuser_file "$DB_NAME" "$ROOT/db/pbx_schema.sql"
echo "Applying IVR / time-route migration..."
run_as_superuser_file "$DB_NAME" "$ROOT/db/pbx_ivr.sql"
echo "Applying holiday / queue / CDR migration..."
run_as_superuser_file "$DB_NAME" "$ROOT/db/pbx_features.sql"
echo "Applying VM notify / email migration..."
run_as_superuser_file "$DB_NAME" "$ROOT/db/pbx_notify.sql"
echo "Applying CRM webhook migration..."
run_as_superuser_file "$DB_NAME" "$ROOT/db/pbx_webhooks.sql"
echo "Applying MiniAI STT/TTS/LLM migration..."
run_as_superuser_file "$DB_NAME" "$ROOT/db/pbx_miniai.sql"
echo "Applying VM PIN / MWI seed..."
run_as_superuser_file "$DB_NAME" "$ROOT/db/pbx_vm_features.sql"
echo "Seeding laptop extensions..."
run_as_superuser_file "$DB_NAME" "$ROOT/db/pbx_seed_laptop.sql"

run_as_superuser "
GRANT ALL ON SCHEMA public TO ${DB_USER};
GRANT ALL PRIVILEGES ON ALL TABLES IN SCHEMA public TO ${DB_USER};
GRANT ALL PRIVILEGES ON ALL SEQUENCES IN SCHEMA public TO ${DB_USER};
" "$DB_NAME"

echo
echo "OK. Conninfo:"
echo "  host=127.0.0.1 port=5432 user=${DB_USER} password=${DB_PASS} dbname=${DB_NAME}"
PGPASSWORD="$DB_PASS" psql -h 127.0.0.1 -U "$DB_USER" -d "$DB_NAME" -c \
    "SELECT extension, sip_domain, password FROM pbx_extension WHERE enabled ORDER BY extension;"
