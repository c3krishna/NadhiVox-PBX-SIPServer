#!/bin/bash
# build_app.sh — build the integrated single-threaded SIP gateway (Ubuntu 24.04)
# Prereqs: apt install g++ make libboost-all-dev \
#          libssl-dev libsrtp2-dev libopus-dev zlib1g-dev
# Note: MySQL client is NOT required (config is INI-based).
set -e
CXX=g++
FLAGS="-std=c++14 -O2 -DBOOST_BIND_GLOBAL_PLACEHOLDERS -DSIPGW_WITH_OPUS -I include -I third_party/postgresql -I third_party"
mkdir -p obj
for f in SIPParser SIPRequest SIPResponse SIPURI SDPData SIPError; do
    echo "  CC  telephony/$f.cpp"
    $CXX $FLAGS -c include/telephony/$f.cpp -o obj/$f.o
done
echo "  CC  util/Numerals.cpp"
$CXX $FLAGS -c src/Numerals.cpp -o obj/Numerals.o
echo "  CC  sipgw_app.cpp"
$CXX $FLAGS -c src/sipgw_app.cpp -o obj/sipgw_app.o
echo "  LD  sipgw_app"
$CXX -o sipgw_app obj/*.o \
    -lssl -lcrypto -lsrtp2 -lz \
    -l:libopus.so.0 -lboost_system -lboost_random -lboost_thread -lpthread -l:libpq.so.5
echo "OK: ./sipgw_app [gateway.ini] [gw_name]"
