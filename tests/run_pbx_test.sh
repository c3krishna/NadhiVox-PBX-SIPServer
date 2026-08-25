set -e
# Postgres does not persist across tool calls in this sandbox: bring it up,
# seed, run the gateway and the tests all inside one invocation.
service postgresql start >/dev/null 2>&1 || pg_ctlcluster 16 main start >/dev/null 2>&1 || true
for i in $(seq 1 25); do pg_isready -q && break; sleep 0.4; done
pg_isready || { echo "postgres did not start"; exit 1; }

su postgres -c "psql -tAc \"SELECT 1 FROM pg_roles WHERE rolname='postgres'\"" >/dev/null
su postgres -c "dropdb --if-exists sipgw" >/dev/null 2>&1 || true
su postgres -c "createdb sipgw"
su postgres -c "psql -q -c \"ALTER USER postgres PASSWORD 'sipgwtest'\""
su postgres -c "psql -q -d sipgw -f /home/claude/pbx/SIPGW_App/db/pbx_schema.sql"
su postgres -c "psql -q -d sipgw -f /home/claude/pbx/SIPGW_App/db/pbx_seed_test.sql"
echo "[db ready]"

cd /home/claude/pbx/SIPGW_App
sed -e 's/^local_sip_ip=.*/local_sip_ip=127.0.0.1/' \
    -e 's/^local_media_ip=.*/local_media_ip=127.0.0.1/' \
    -e 's/^register_required=1/register_required=0/' \
    -e 's/^\[gateway\]/[gateway]\ndb_enabled=1\ndb_conninfo=host=127.0.0.1 port=5432 user=postgres password=sipgwtest dbname=sipgw\npbx_refresh_seconds=5\npbx_qualify_seconds=3/' \
    gateway.ini > /tmp/gw_pbx.ini

./sipgw_app /tmp/gw_pbx.ini > /tmp/gw.log 2>&1 &
GWPID=$!
sleep 2
if ! kill -0 $GWPID 2>/dev/null; then echo "gateway died:"; cat /tmp/gw.log; exit 1; fi
echo "[gateway up pid=$GWPID]"
grep -a "PBX:" /tmp/gw.log || true

su postgres -c "python3 /home/claude/pbx/SIPGW_App/tests/test_pbx_routing.py"
RC=$?
kill $GWPID 2>/dev/null || true
echo "--- gateway log (PBX lines) ---"
grep -a "\[PBX\]\|\[REGISTRAR\]" /tmp/gw.log | head -20
exit $RC
