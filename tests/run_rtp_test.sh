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
run_case() {                       # $1 = latch mode, $2 = extra test args
  sed -e 's/^local_sip_ip=.*/local_sip_ip=127.0.0.1/' \
      -e 's/^local_media_ip=.*/local_media_ip=127.0.0.2/' \
      -e 's/^register_required=1/register_required=0/' \
      -e "s|^\[gateway\]|[gateway]\ndb_enabled=1\ndb_conninfo=host=127.0.0.1 port=5432 user=postgres password=sipgwtest dbname=sipgw\npbx_qualify_seconds=600\npbx_refresh_seconds=600\nrtp_latch_mode=$1|" \
      gateway.ini > /tmp/gw_rtp.ini
  su postgres -c "psql -q -d sipgw -c 'DELETE FROM pbx_binding'"
  ./sipgw_app /tmp/gw_rtp.ini > /tmp/gw_rtp_$1.log 2>&1 &
  local PID=$!
  sleep 2
  kill -0 $PID 2>/dev/null || { echo "gateway died:"; cat /tmp/gw_rtp_$1.log; return 1; }
  su postgres -c "python3 /home/claude/pbx/SIPGW_App/tests/test_rtp_latching.py $2"
  local RC=$?
  kill $PID 2>/dev/null || true
  sleep 0.5
  return $RC
}

echo "############ CASE A: rtp_latch_mode=0 (pre-latch behaviour) ############"
run_case 0 "--expect-fail" || A=1
echo "############ CASE B: rtp_latch_mode=1 (latching enabled) ##############"
run_case 1 "" || B=1
echo "--- latch log lines from CASE B ---"
grep -a "RTP-LATCH" /tmp/gw_rtp_1.log | head -5 || echo "(none)"
[ -z "$A" ] && [ -z "$B" ]
