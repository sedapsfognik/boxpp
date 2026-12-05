#!/usr/bin/env bash
# A walk through the ledger, against the local environment (infra/local):
# deposits, an idempotent repeat, P2P transfers (and the ledger refusing two of
# them), a withdrawal paid by a RabbitMQ event, a journal entry read back, a
# reversal, and the reconciliation job's verdict.
#
#   examples/ledger_service/scripts/story.sh
#
# Every run uses fresh transactions and keys, so it can run again; balances add up.
set -euo pipefail

PUBLIC=${PUBLIC:-http://localhost:9180}
ADMIN=${ADMIN:-http://localhost:9181}
PUBLIC_KEY=${PUBLIC_KEY:-public-api-key-change-in-production}
ADMIN_KEY=${ADMIN_KEY:-secret-api-key-change-in-production}
SERVICE=${SERVICE:-ledger-service-service}
RABBITMQ=${RABBITMQ:-ledger-service-rabbitmq-payments}

run=$(date +%s)
alice=$((run % 100000 * 10 + 1))
bob=$((alice + 1))
uuid() { python3 -c 'import uuid; print(uuid.uuid4())'; }
pretty() { python3 -c 'import json,sys; print(json.dumps(json.load(sys.stdin), indent=2))'; }
field() { python3 -c "import json,sys; print(json.load(sys.stdin)['$1'])"; }

step() { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
# post <path> <json> → prints "<status> <body>"
post() {
  curl -s -o /tmp/ledger-story.body -w '%{http_code}' -X POST "$ADMIN$1" \
    -H "X-API-Key: $ADMIN_KEY" -H 'Content-Type: application/json' -d "$2"
  printf ' '; cat /tmp/ledger-story.body; echo
}
get() { curl -s -H "X-API-Key: $PUBLIC_KEY" "$PUBLIC$1"; }
expect() { # expect <status> <"status body"> <what>
  local status=${2%% *}
  if [[ $status == "$1" ]]; then printf '\033[32mok\033[0m %s (%s)\n' "$3" "$status"
  else printf '\033[31mFAILED\033[0m %s: expected %s, got %s\n' "$3" "$1" "$2"; exit 1; fi
}
balances() { get "/players/$1/balances" | pretty; }

step "Health"
curl -s "$PUBLIC/health"; echo

step "Alice ($alice) deposits 100.00 EUR through stripe"
deposit=$(uuid)
out=$(post /deposits "{\"player\":$alice,\"currency\":\"EUR\",\"amount\":10000,\"provider\":\"stripe\",\"transaction\":\"$deposit\"}")
expect 200 "$out" "deposit posted"; echo "${out#* }" | pretty

step "The provider's webhook arrives again: the same deposit, one entry"
out=$(post /deposits "{\"player\":$alice,\"currency\":\"EUR\",\"amount\":10000,\"provider\":\"stripe\",\"transaction\":\"$deposit\"}")
expect 200 "$out" "repeat is already_posted"; echo "${out#* }"

step "Alice sends Bob ($bob) 30.00"
out=$(post /transfers "{\"from_player\":$alice,\"to_player\":$bob,\"currency\":\"EUR\",\"amount\":3000,\"idempotency_key\":\"story-$run-p2p\"}")
expect 200 "$out" "transfer posted"
transfer=$(echo "${out#* }" | field entry)

step "Same key, different amount: a conflict, not a second transfer"
out=$(post /transfers "{\"from_player\":$alice,\"to_player\":$bob,\"currency\":\"EUR\",\"amount\":3100,\"idempotency_key\":\"story-$run-p2p\"}")
expect 409 "$out" "idempotency conflict"

step "Bob tries to send 1000.00 he doesn't have"
out=$(post /transfers "{\"from_player\":$bob,\"to_player\":$alice,\"currency\":\"EUR\",\"amount\":100000,\"idempotency_key\":\"story-$run-overdraft\"}")
expect 422 "$out" "insufficient funds"

step "Bad input never reaches the ledger"
out=$(post /transfers "{\"from_player\":$alice,\"to_player\":$bob,\"currency\":\"XXX\",\"amount\":-5,\"idempotency_key\":\"\"}")
expect 400 "$out" "invalid request"

step "Alice requests a 50.00 withdrawal: available → pending"
withdrawal=$(uuid)
out=$(post /withdrawals "{\"player\":$alice,\"currency\":\"EUR\",\"amount\":5000,\"provider\":\"stripe\",\"transaction\":\"$withdrawal\"}")
expect 200 "$out" "withdrawal requested"

step "The payments service publishes withdrawal_paid on RabbitMQ (1.00 fee kept by the house)"
docker exec "$RABBITMQ" sh -c 'rabbitmqadmin -u "$RABBITMQ_DEFAULT_USER" -p "$RABBITMQ_DEFAULT_PASS" publish exchange=payments.events routing_key=payment.withdrawal.paid payload="$0"' \
  "{\"event\":\"withdrawal_paid\",\"player\":$alice,\"currency\":\"EUR\",\"amount\":5000,\"provider\":\"stripe\",\"transaction\":\"$withdrawal\",\"fee_to_house\":100}"
pending() {
  get "/players/$alice/balances" | python3 -c 'import json,sys; a=[x for x in json.load(sys.stdin)["accounts"] if x["type"]=="player_pending_withdrawal"]; print(a[0]["balance"] if a else 0)'
}
for _ in 1 2 3 4 5 6 7 8 9 10; do [[ $(pending) == 0 ]] && break; sleep 0.5; done
if [[ $(pending) == 0 ]]; then printf '\033[32mok\033[0m the event was posted: nothing left pending\n'
else printf '\033[31mFAILED\033[0m the withdrawal is still pending\n'; exit 1; fi

step "Balances"
balances "$alice"
balances "$bob"

step "The transfer as the journal stored it (entry $transfer)"
get "/entries/$transfer" | pretty

step "Reverse the transfer: a new entry, the original never changes"
out=$(post /reversals "{\"entry\":$transfer,\"actor\":\"support:7\",\"comment\":\"sent to the wrong player (story)\"}")
expect 200 "$out" "reversal posted"; echo "${out#* }" | pretty
out=$(post /reversals "{\"entry\":$transfer,\"actor\":\"support:7\",\"comment\":\"again\"}")
expect 200 "$out" "second reversal is already_posted"

step "Bob after the reversal"
balances "$bob"

step "Reconciliation (chron/reconcile, every minute)"
docker logs "$SERVICE" 2>&1 | grep "\[ledger\] reconciled\|violated" | tail -3

printf '\n\033[1;32mStory complete.\033[0m\n'
