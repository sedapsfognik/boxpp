#!/usr/bin/env bash
# billing + the ledger + the PSP emulator on this machine, in Docker, then the load test against them:
# the same flows as on DigitalOcean (run.sh), at a small rate, to see the whole cycle work before a deploy.
#
#   examples/billing_service/tests/load/local.sh up        # start the stack (fresh databases)
#   RATE=5 DURATION=1m examples/billing_service/tests/load/local.sh test
#   examples/billing_service/tests/load/local.sh down
#
# The images must exist (from the repository root):
#   docker build -f examples/ledger_service/docker/Dockerfile.builder --target runtime -t ledger-service:load .
#   docker build -f examples/billing_service/docker/Dockerfile.builder --target runtime -t billing-service:load .
#   docker build -t psp-emulator:load examples/billing_service/tests/psp_emulator
#
# Everything is on the Docker network billing-load, its containers named bl-*; the settings, keys and P2Pay's
# key pair are written to $STATE (default /tmp/billing-load), never into the repository.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
billing=$(cd "$here/../.." && pwd)
ledger=$(cd "$billing/../ledger_service" && pwd)
STATE=${STATE:-/tmp/billing-load}
NETWORK=billing-load
LEDGER_IMAGE=${LEDGER_IMAGE:-ledger-service:load}
BILLING_IMAGE=${BILLING_IMAGE:-billing-service:load}
PSP_EMULATOR_IMAGE=${PSP_EMULATOR_IMAGE:-psp-emulator:load}
POSTGRES_IMAGE=${POSTGRES_IMAGE:-postgres:18-alpine}
RABBITMQ_IMAGE=${RABBITMQ_IMAGE:-rabbitmq:3-management-alpine}
DBMATE_IMAGE=${DBMATE_IMAGE:-ghcr.io/amacneil/dbmate:2.21}
K6_IMAGE=${K6_IMAGE:-grafana/k6:0.57.0}

containers=(bl-billing bl-psp-emulator bl-ledger bl-rabbitmq bl-postgres)

down() {
  docker rm -f "${containers[@]}" >/dev/null 2>&1 || true
  docker network rm "$NETWORK" >/dev/null 2>&1 || true
}

wait_for() { # <what> <command…>: up to a minute
  local what=$1
  shift
  for _ in $(seq 60); do
    if "$@" >/dev/null 2>&1; then return 0; fi
    sleep 1
  done
  echo "$what did not come up" >&2
  return 1
}

migrate() { # <user> <database> <migrations dir>
  docker run --rm --network "$NETWORK" -v "$3:/db/migrations:ro" "$DBMATE_IMAGE" \
    --url "postgres://$1:$1@bl-postgres:5432/$2?sslmode=disable" --migrations-dir /db/migrations --no-dump-schema up
}

up() {
  down
  mkdir -p "$STATE"
  openssl ecparam -name prime256v1 -genkey -noout | openssl pkcs8 -topk8 -nocrypt -out "$STATE/p2pay.key"
  openssl ec -in "$STATE/p2pay.key" -pubout -out "$STATE/p2pay.pub" 2>/dev/null
  python3 "$here/local_settings.py" "$STATE" "$STATE/p2pay.pub" "$STATE/p2pay.key"

  docker network create "$NETWORK" >/dev/null
  docker run -d --name bl-postgres --network "$NETWORK" -e POSTGRES_PASSWORD=postgres "$POSTGRES_IMAGE" \
    -c max_connections=200 >/dev/null
  docker run -d --name bl-rabbitmq --network "$NETWORK" "$RABBITMQ_IMAGE" >/dev/null
  wait_for postgres docker exec bl-postgres pg_isready -U postgres
  wait_for postgres docker exec bl-postgres psql -U postgres -c 'select 1'
  for service in ledger billing; do
    docker exec bl-postgres psql -q -U postgres -c "CREATE USER $service PASSWORD '$service'" \
      -c "CREATE DATABASE ${service}_db OWNER $service"
  done
  migrate ledger ledger_db "$ledger/db/ledger/migrations"
  migrate billing billing_db "$billing/db/billing/migrations"
  docker exec -i bl-postgres psql -q -v ON_ERROR_STOP=1 -U billing billing_db < "$here/seed.sql"
  # The node answers ping before its AMQP listener takes connections, and a boxpp service that finds no
  # listener never connects again (docs/HANDOVER.md, F2): wait for the port itself.
  wait_for rabbitmq docker exec bl-rabbitmq rabbitmq-diagnostics -q check_port_connectivity

  docker run -d --name bl-ledger --network "$NETWORK" -p 29180:9180 -p 29181:9181 \
    -v "$STATE/ledger.json:/app/config/settings.json:ro" "$LEDGER_IMAGE" >/dev/null
  docker run -d --name bl-psp-emulator --network "$NETWORK" -p 29300:9300 \
    -v "$STATE/psp_emulator.json:/config/settings.json:ro" "$PSP_EMULATOR_IMAGE" >/dev/null
  wait_for ledger curl -sf http://localhost:29180/health
  wait_for psp-emulator curl -sf http://localhost:29300/health
  docker run -d --name bl-billing --network "$NETWORK" -p 29280:9280 -p 29281:9281 -p 29282:9282 \
    -v "$STATE/billing.json:/app/config/settings.json:ro" "$BILLING_IMAGE" >/dev/null
  wait_for billing curl -sf http://localhost:29280/health
  echo "up: billing :29280-29282, ledger :29180-29181, PSP emulator :29300; settings and keys in $STATE"
}

test_run() {
  # shellcheck disable=SC1091
  source "$STATE/keys.env"
  docker run --rm -i --network "$NETWORK" -v "$here:/scripts:ro" "$K6_IMAGE" run --quiet \
    -e PUBLIC_URL=http://bl-billing:9280 -e ADMIN_URL=http://bl-billing:9281 \
    -e LEDGER_PUBLIC_URL=http://bl-ledger:9180 -e PSP_EMULATOR_URL=http://bl-psp-emulator:9300 \
    -e PUBLIC_KEY="$BILLING_PUBLIC_KEY" -e ADMIN_KEY="$BILLING_ADMIN_KEY" -e LEDGER_PUBLIC_KEY="$LEDGER_PUBLIC_KEY" \
    -e RATE="${RATE:-5}" -e DURATION="${DURATION:-1m}" -e RAMP="${RAMP:-10s}" -e PSPS="${PSPS:-}" \
    -e WITHDRAW_PERCENT="${WITHDRAW_PERCENT:-50}" /scripts/billing.js
}

case "${1:-}" in
  up) up ;;
  test) test_run ;;
  down) down ;;
  *) echo "usage: $0 up|test|down" >&2; exit 1 ;;
esac
