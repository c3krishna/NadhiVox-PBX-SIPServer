set -e
service postgresql start >/dev/null 2>&1 || pg_ctlcluster 16 main start >/dev/null 2>&1 || true
for i in $(seq 1 25); do pg_isready -q && break; sleep 0.4; done
pg_isready -q || { echo "postgres did not start"; exit 1; }
su postgres -c "dropdb --if-exists sipgw" >/dev/null 2>&1 || true
su postgres -c "createdb sipgw"
su postgres -c "psql -q -c \"ALTER USER postgres PASSWORD 'sipgwtest'\""
su postgres -c "psql -q -d sipgw -f /home/claude/pbx/SIPGW_App/db/pbx_schema.sql"
su postgres -c "psql -q -d sipgw -f /home/claude/pbx/SIPGW_App/db/pbx_seed_test.sql"

cd /home/claude/pbx/SIPGW_App
sed -e 's/^local_sip_ip=.*/local_sip_ip=127.0.0.1/' \
    -e 's/^local_media_ip=.*/local_media_ip=127.0.0.2/' \
    -e 's/^register_required=1/register_required=0/' \
    -e "s|^\[gateway\]|[gateway]\ndb_enabled=1\ndb_conninfo=host=127.0.0.1 port=5432 user=postgres password=sipgwtest dbname=sipgw\npbx_qualify_seconds=600\npbx_refresh_seconds=600|" \
    gateway.ini > /tmp/gw_fw.ini
./sipgw_app /tmp/gw_fw.ini > /tmp/gw_fw.log 2>&1 &
GWPID=$!
sleep 2
kill -0 $GWPID 2>/dev/null || { echo "gateway died:"; cat /tmp/gw_fw.log; exit 1; }
set +e
su postgres -c "python3 /home/claude/pbx/SIPGW_App/tests/test_call_forwarding.py"
RC=$?
kill $GWPID 2>/dev/null || true
echo "--- forwarding decisions from the gateway log ---"
grep -a "\[PBX\]" /tmp/gw_fw.log | head -30
exit $RC
