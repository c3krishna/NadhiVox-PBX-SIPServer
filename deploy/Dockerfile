# sipgw_app on Ubuntu 24.04 (Boost 1.83: newer Boost dropped boost_system and deprecated Asio calls this code uses)
FROM ubuntu:24.04 AS build
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends g++ make libboost-dev libboost-system-dev \
      libboost-thread-dev libboost-random-dev libssl-dev libsrtp2-dev libopus-dev zlib1g-dev libpq5 >/dev/null
WORKDIR /src
COPY build_app.sh ./
COPY include include
COPY src src
COPY third_party third_party
RUN ./build_app.sh

FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends libssl3t64 libsrtp2-1 libopus0 zlib1g libpq5 \
      libboost-system1.83.0 libboost-thread1.83.0 libboost-random1.83.0 openssl ca-certificates >/dev/null \
 && rm -rf /var/lib/apt/lists/* && mkdir -p /var/lib/sipgw/media /var/lib/sipgw/recordings /etc/sipgw/certs
COPY --from=build /src/sipgw_app /usr/local/bin/sipgw_app
COPY deploy/sipgw-entrypoint.sh /usr/local/bin/sipgw-entrypoint.sh
WORKDIR /var/lib/sipgw
ENTRYPOINT ["/usr/local/bin/sipgw-entrypoint.sh"]
