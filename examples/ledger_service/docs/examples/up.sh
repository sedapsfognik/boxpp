#!/usr/bin/env bash
# Starts what docs/examples/render.py runs against, next to the local environment
# (tools/boxpp-terraform … apply): an empty database `ledger_docs` in the local PostgreSQL, migrated
# from db/ledger/migrations, and a second ledger_service on ports 19180/19181 over it. Its RabbitMQ
# points nowhere on purpose, so it never takes the local service's payment events.
#
#   docs/examples/up.sh [image]     # default image: ledger-service (the Docker build's tag)
#   docs/examples/up.sh down        # stop it and drop the database
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
service_dir="$(cd "$here/../.." && pwd)"
postgres=ledger-service-postgres-ledger
container=ledger-docs-service
image="${1:-ledger-service}"

psql() { docker exec -i "$postgres" psql -q -v ON_ERROR_STOP=1 -U ledger "$@"; }

docker rm -f "$container" >/dev/null 2>&1 || true
psql -d ledger -c "DROP DATABASE IF EXISTS ledger_docs"
if [ "$image" = down ]; then
  exit 0
fi

psql -d ledger -c "CREATE DATABASE ledger_docs"
for migration in "$service_dir"/db/ledger/migrations/*.sql; do
  awk '/^-- migrate:up/{up=1; next} /^-- migrate:down/{up=0} up' "$migration" | psql -d ledger_docs
done

# The local service's settings, pointed at ledger_docs and at no RabbitMQ.
settings="$(mktemp -d)/settings.json"
docker exec ledger-service-service cat /app/config/settings.json | python3 -c '
import json, sys
settings = json.load(sys.stdin)
for database in settings["postgres"]:  # ledger and ledger_replica, the same database here
    database["database"] = "ledger_docs"
settings["rabbitmq"][0]["host"] = "no-such-rabbit.invalid"
json.dump(settings, sys.stdout)' >"$settings"

network="$(docker inspect "$postgres" --format '{{range $name, $_ := .NetworkSettings.Networks}}{{$name}}{{end}}')"
docker run -d --name "$container" --network "$network" -p 19180:9180 -p 19181:9181 \
  -v "$settings:/app/config/settings.json:ro" "$image" /app/ledger_service /app/config/settings.json >/dev/null

for _ in $(seq 1 30); do
  if curl -fs localhost:19180/health >/dev/null 2>&1; then
    echo "ledger_docs service up on :19180 / :19181 ($image)"
    exit 0
  fi
  sleep 1
done
docker logs "$container" | tail -20
exit 1
