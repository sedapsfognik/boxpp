#!/usr/bin/env bash
# A walk through the ledger, against the local environment (infra/local):
# deposits, an idempotent repeat, P2P transfers (and the ledger refusing two of
# them), a withdrawal paid by a RabbitMQ event, a journal entry read back, a
# reversal, then the platform's other operations (COMPATIBILITY.md): a poker
# hand from per-player nets, a tournament with a pool, chips and a rebuy, a casino
# bonus, held deposits, a chargeback, its write-off and a confiscation - and the
# reconciliation job's verdict.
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
# Against the cluster (infra/digitalocean), with the port-forward open:
#   KUBE_NAMESPACE=ledger SERVICE=deploy/ledger-service-chron RABBITMQ=ledger-service-rabbitmq-payments-0 \
#   PUBLIC_KEY=... ADMIN_KEY=... scripts/story.sh
KUBE_NAMESPACE=${KUBE_NAMESPACE:-}

in_rabbitmq() {
  if [[ -n $KUBE_NAMESPACE ]]; then kubectl -n "$KUBE_NAMESPACE" exec "$RABBITMQ" -- "$@"
  else docker exec "$RABBITMQ" "$@"; fi
}
service_logs() {
  if [[ -n $KUBE_NAMESPACE ]]; then kubectl -n "$KUBE_NAMESPACE" logs "$SERVICE" 2>&1
  else docker logs "$SERVICE" 2>&1; fi
}

# Every value on the wire is a number or an enum (protocol/spec/enums):
EUR=978                # Currency: ISO 4217 numeric
CHIP=2001              # Currency: the ledger's own code for tournament chips
REAL=1                 # MoneyType: real money
CHIPS=4                # MoneyType: tournament chips
SKRILL=1               # PaymentProvider
LOGIC_ERROR_RESTORE=3  # UpdateBalanceReason
PENDING_WITHDRAWAL=4   # AccountType: player_pending_withdrawal
SHOWDOWN_WIN_LOSS=24   # UpdateBalanceReason
CASINO_BET=74          # UpdateBalanceReason
CASINO_WIN=75          # UpdateBalanceReason
MANUAL_BALANCE_EDIT=2  # UpdateBalanceReason
BUY_IN=12              # UpdateBalanceReason
REBUY=13               # UpdateBalanceReason
REFUNDED_CARD=81       # UpdateBalanceReason: DepositRefundedByPrmNonVerifiedCard
FROM_AVAILABLE=1       # ConfiscatedFrom
FROM_WITHHELD=3        # ConfiscatedFrom

# Every amount is Funds (money type, currency, cents); a kind of money without one is a MoneyConfig.
funds() { printf '{"money_type_id":%s,"currency_id":%s,"amount":%s}' "$REAL" "$EUR" "$1"; }
chips() { printf '{"money_type_id":%s,"currency_id":%s,"amount":%s}' "$CHIPS" "$CHIP" "$1"; }
euros() { printf '{"money_type_id":%s,"currency_id":%s}' "$REAL" "$EUR"; }
chipConfig() { printf '{"money_type_id":%s,"currency_id":%s}' "$CHIPS" "$CHIP"; }

run=$(date +%s)
alice=$((run % 100000 * 10 + 1))
bob=$((alice + 1))
carol=$((alice + 2))
dave=$((alice + 3))
erin=$((alice + 4))
uuid() { python3 -c 'import uuid; print(uuid.uuid4())'; }
pretty() { python3 -c 'import json,sys; print(json.dumps(json.load(sys.stdin), indent=2))'; }
field() { python3 -c "import json,sys; print(json.load(sys.stdin)['$1'])"; }

step() { printf '\n\033[1;36m== %s\033[0m\n' "$*"; }
# batch <path> <json list> → prints "<http status> <list of receipts>"
batch() {
  curl -s -o /tmp/ledger-story.body -w '%{http_code}' -X POST "$ADMIN$1" \
    -H "X-API-Key: $ADMIN_KEY" -H 'Content-Type: application/json' -d "$2"
  printf ' '; cat /tmp/ledger-story.body; echo
}
# post <path> <json> → one operation as a batch of one; prints "<status> <receipt>", the status
# being the item's result as HTTP would say it (posted 200, conflict 409, refused 422, invalid 400,
# unavailable 503). A body the endpoint rejects as a whole keeps its own status.
post() {
  local out status
  out=$(batch "$1" "[$2]")
  status=${out%% *}
  if [[ $status != 207 ]]; then echo "$out"; return; fi
  echo "${out#* }" | python3 -c '
import json, sys
r = json.load(sys.stdin)[0]
code = {1: 200, 2: 200, 3: 200, 4: 422, 5: 422, 6: 422, 7: 409, 8: 400, 9: 503, 10: 503}[r["result"]]
print(code, json.dumps(r))'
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

step "Alice ($alice) deposits 100.00 EUR through Skrill"
deposit=$(uuid)
out=$(post /deposit/approve "{\"player_id\":$alice,\"funds\":$(funds 10000),\"provider\":$SKRILL,\"transaction_id\":\"$deposit\"}")
expect 200 "$out" "deposit posted"; echo "${out#* }" | pretty

step "The provider's webhook arrives again: the same deposit, one entry"
out=$(post /deposit/approve "{\"player_id\":$alice,\"funds\":$(funds 10000),\"provider\":$SKRILL,\"transaction_id\":\"$deposit\"}")
expect 200 "$out" "repeat is already_posted"; echo "${out#* }"

step "Alice sends Bob ($bob) 30.00"
out=$(post /p2p/transfer "{\"from_player_id\":$alice,\"to_player_id\":$bob,\"funds\":$(funds 3000),\"idempotency_key\":\"story-$run-p2p\"}")
expect 200 "$out" "transfer posted"
transfer=$(echo "${out#* }" | field journal_entry_id)

step "Same key, different amount: a conflict, not a second transfer"
out=$(post /p2p/transfer "{\"from_player_id\":$alice,\"to_player_id\":$bob,\"funds\":$(funds 3100),\"idempotency_key\":\"story-$run-p2p\"}")
expect 409 "$out" "idempotency conflict"

step "Bob tries to send 1000.00 he doesn't have"
out=$(post /p2p/transfer "{\"from_player_id\":$bob,\"to_player_id\":$alice,\"funds\":$(funds 100000),\"idempotency_key\":\"story-$run-overdraft\"}")
expect 422 "$out" "insufficient funds"

step "Bad input never reaches the ledger"
out=$(post /p2p/transfer "{\"from_player_id\":$alice,\"to_player_id\":$bob,\"funds\":{\"money_type_id\":1,\"currency_id\":999,\"amount\":-5},\"idempotency_key\":\"\"}")
expect 400 "$out" "invalid request"

step "Alice requests a 50.00 withdrawal: available → pending"
withdrawal=$(uuid)
out=$(post /withdrawal/request "{\"player_id\":$alice,\"funds\":$(funds 5000),\"provider\":$SKRILL,\"transaction_id\":\"$withdrawal\"}")
expect 200 "$out" "withdrawal requested"

step "The payments service publishes withdrawal_paid on RabbitMQ (1.00 fee kept by the house)"
in_rabbitmq sh -c 'rabbitmqadmin -u "$RABBITMQ_DEFAULT_USER" -p "$RABBITMQ_DEFAULT_PASS" publish exchange=payments.events routing_key=payment.withdrawal.paid payload="$0"' \
  "{\"event\":\"withdrawal_paid\",\"player_id\":$alice,\"funds\":$(funds 5000),\"provider\":$SKRILL,\"transaction_id\":\"$withdrawal\",\"fee_to_house\":$(funds 100)}"
pending() {
  get "/players/$alice/balances" | python3 -c 'import json,sys; a=[x for x in json.load(sys.stdin)["accounts"] if x["type_id"]=='"$PENDING_WITHDRAWAL"']; print(a[0]["balance"] if a else 0)'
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
out=$(post /entry/reverse "{\"journal_entry_id\":$transfer,\"actor\":\"support:7\",\"comment\":\"sent to the wrong player (story)\",\"reason_id\":$LOGIC_ERROR_RESTORE}")
expect 200 "$out" "reversal posted"; echo "${out#* }" | pretty
out=$(post /entry/reverse "{\"journal_entry_id\":$transfer,\"actor\":\"support:7\",\"comment\":\"again\",\"reason_id\":$LOGIC_ERROR_RESTORE}")
expect 200 "$out" "second reversal is already_posted"

step "Bob after the reversal"
balances "$bob"

step "Staff adjust Bob: +5.00, then -2.00 (one signed amount, never 0)"
adjust() { # adjust <signed cents> <key>
  post /balance/adjust "{\"player_id\":$bob,\"funds\":$(funds $1),\"actor\":\"story-ops\",\"comment\":\"story correction\",\"idempotency_key\":\"story-$run-$2\",\"reason_id\":$MANUAL_BALANCE_EDIT}"
}
expect 200 "$(adjust 500 adjust-credit)" "+5.00 posted"
expect 200 "$(adjust -200 adjust-debit)" "-2.00 posted"
expect 400 "$(adjust 0 adjust-zero)" "a zero adjustment never reaches the ledger"
expect 422 "$(adjust -100000 adjust-overdraft)" "taking more than Bob has is refused"
available=$(get "/players/$bob/balances" | python3 -c 'import json,sys; print(sum(a["balance"] for a in json.load(sys.stdin)["accounts"] if a["type_id"] == 1))')
[[ $available == 300 ]] && printf '\033[32mok\033[0m Bob has 3.00 available\n' || { printf '\033[31mFAILED\033[0m Bob has %s available, expected 300\n' "$available"; exit 1; }

step "Carol ($carol) and Dave ($dave) deposit 100.00 each, in one batch with a bad third item"
deposit=$(uuid)
out=$(batch /deposit/approve "[{\"player_id\":$carol,\"funds\":$(funds 10000),\"provider\":$SKRILL,\"transaction_id\":\"$deposit\"},{\"player_id\":$dave,\"funds\":$(funds 10000),\"provider\":$SKRILL,\"transaction_id\":\"$(uuid)\"},{\"player_id\":$dave,\"funds\":$(funds 500),\"provider\":$SKRILL,\"transaction_id\":\"$deposit\"}]")
expect 207 "$out" "the batch is answered item by item"
results=$(echo "${out#* }" | python3 -c 'import json,sys; print(" ".join(str(r["result"]) for r in json.load(sys.stdin)))')
[[ $results == "1 1 7" ]] && printf '\033[32mok\033[0m two deposits posted, the third (a reused transaction) refused on its own\n' \
  || { printf '\033[31mFAILED\033[0m results %s, expected 1 1 7\n' "$results"; exit 1; }
expect 400 "$(batch /deposit/approve "{\"player_id\":$carol}")" "a body that isn't a list is refused whole"

step "Poker: both wait for a seat, sit down with 40.00, and play one hand"
table="story-$run-table"
for p in $carol $dave; do
  out=$(post /poker/waitlist/reserve "{\"player_id\":$p,\"waitlist_entry_id\":\"story-$run-e$p\",\"funds\":$(funds 5000),\"idempotency_key\":\"story-$run-wl$p\"}")
  expect 200 "$out" "waitlist reserve ($p)"
  out=$(post /poker/buy_in "{\"player_id\":$p,\"waitlist_entry_id\":\"story-$run-e$p\",\"table_id\":\"$table\",\"funds\":$(funds 4000),\"idempotency_key\":\"story-$run-seat$p\",\"reason_id\":$BUY_IN}")
  expect 200 "$out" "seated with 40.00, 10.00 back to available ($p)"
done
# Participation rake is fractional (24.666…c and 25.333…c of the 50c): the points keep it exact.
hand="{\"idempotency_key\":\"hand:$table:h1\",\"table_id\":\"$table\",\"hand_id\":\"h1\",\"reason_id\":$SHOWDOWN_WIN_LOSS,\"rake\":$(funds 50),\"players\":[{\"player_id\":$carol,\"net\":$(funds 1450),\"participation\":24666667,\"left_table\":false},{\"player_id\":$dave,\"net\":$(funds -1500),\"participation\":25333333,\"left_table\":false}]}"
out=$(post /poker/hand_nets/settle "$hand")
expect 200 "$out" "hand settled: Dave's 15.00 to Carol and 0.50 rake to the house; 24666667 and 25333333 rake points"; echo "${out#* }" | pretty
out=$(post /poker/hand_nets/settle "$hand")
expect 200 "$out" "the same hand again is already_posted"
out=$(post /poker/hand_nets/settle "{\"idempotency_key\":\"hand:$table:h2\",\"table_id\":\"$table\",\"hand_id\":\"h2\",\"reason_id\":$SHOWDOWN_WIN_LOSS,\"rake\":{\"money_type_id\":1,\"currency_id\":$EUR,\"amount\":0},\"players\":[{\"player_id\":$carol,\"net\":$(funds 10),\"participation\":0,\"left_table\":false}]}")
expect 400 "$out" "results that don't sum to zero are refused"
out=$(post /poker/cash_out "{\"player_id\":$carol,\"money_config\":$(euros),\"table_id\":\"$table\",\"funds\":$(funds 1000),\"idempotency_key\":\"story-$run-co1\",\"reason_id\":15}")
expect 200 "$out" "Carol takes 10.00 off the table"
for p in $carol $dave; do
  out=$(post /poker/cash_out "{\"player_id\":$p,\"money_config\":$(euros),\"table_id\":\"$table\",\"idempotency_key\":\"story-$run-co$p\",\"reason_id\":15}")
  expect 200 "$out" "leaves the table with the rest ($p)"
done

step "A tournament: buy-ins and a rebuy to the pool, chips, a prize with an overlay, the close"
t="story-$run-T"
for p in $carol $dave; do
  out=$(post /tournament/buy_in "{\"player_id\":$p,\"tournament_id\":\"$t\",\"buy_in\":$(funds 1000),\"fee\":$(funds 100),\"session_id\":\"$t-table\",\"chips\":$(chips 1500),\"idempotency_key\":\"story-$run-tb$p\",\"reason_id\":$BUY_IN}")
  expect 200 "$out" "registered: 10.00 to the pool, 1.00 to the house, 1500 chips ($p)"
  out=$(post /tournament/buy_in "{\"player_id\":$p,\"tournament_id\":\"$t\",\"buy_in\":$(funds 1000),\"fee\":$(funds 100),\"session_id\":\"$t-table\",\"chips\":$(chips 500),\"idempotency_key\":\"story-$run-rb$p\",\"reason_id\":$REBUY}")
  expect 200 "$out" "a rebuy: 10.00 to the pool, 1.00 to the house, 500 chips ($p)"
  out=$(post /tournament/cash_out "{\"player_id\":$p,\"money_config\":$(chipConfig),\"tournament_id\":\"$t\",\"session_id\":\"$t-table\",\"idempotency_key\":\"story-$run-tc$p\"}")
  expect 200 "$out" "all 2000 chips burned at the end ($p)"
done
out=$(post /tournament/prize/award "{\"player_id\":$carol,\"tournament_id\":\"$t\",\"prize_id\":\"1\",\"funds\":$(funds 4500)}")
expect 200 "$out" "45.00 prize: the 40.00 pool plus a 5.00 overlay"
out=$(post /tournament/close "{\"money_config\":$(euros),\"chip_config\":$(chipConfig),\"tournament_id\":\"$t\"}")
expect 200 "$out" "tournament closed (nothing left in the pool)"; echo "${out#* }"

step "A casino bonus: Dave's deposit is its principal"
dep=$(uuid)
bonus="story-$run-bonus"
out=$(post /casino/deposit/reserve "{\"player_id\":$dave,\"deposit_id\":\"$dep\",\"funds\":$(funds 2000)}")
expect 200 "$out" "20.00 reserved"
out=$(post /casino/bonus/activate "{\"player_id\":$dave,\"bonus_id\":\"$bonus\",\"deposit_id\":\"$dep\",\"money_config\":$(euros),\"cashout_cap\":$(funds 10000)}")
expect 200 "$out" "bonus live, cap 100.00"
out=$(post /casino/bet/place "{\"player_id\":$dave,\"aggregator_id\":\"slotegrator\",\"round_id\":\"r1\",\"aggregator_tx_id\":\"story-$run-bet1\",\"stake\":$(funds 500),\"bonus_id\":\"$bonus\",\"reason_id\":$CASINO_BET}")
expect 200 "$out" "a 5.00 stake from the principal"
out=$(post /casino/win/pay "{\"player_id\":$dave,\"aggregator_id\":\"slotegrator\",\"round_id\":\"r1\",\"aggregator_tx_id\":\"story-$run-win1\",\"funds\":$(funds 3000),\"bonus_id\":\"$bonus\",\"reason_id\":$CASINO_WIN}")
expect 200 "$out" "a 30.00 win, held by the bonus"
out=$(post /casino/win/pay "{\"player_id\":$dave,\"aggregator_id\":\"slotegrator\",\"round_id\":\"r2\",\"aggregator_tx_id\":\"story-$run-win2\",\"funds\":{\"money_type_id\":1,\"currency_id\":$EUR,\"amount\":0},\"bonus_id\":\"$bonus\",\"reason_id\":$CASINO_WIN}")
expect 200 "$out" "a lost round posts nothing"; echo "${out#* }"
out=$(post /casino/bonus/settle "{\"player_id\":$dave,\"bonus_id\":\"$bonus\",\"campaign_id\":\"welcome\",\"settlement_id\":\"$bonus\",\"bonus_balance\":$(funds 9000),\"completed\":true}")
expect 200 "$out" "completed: 30.00 held + 70.00 bonus money released (cap 100.00), principal unlocked"; echo "${out#* }" | pretty

step "Carol and Dave"
balances "$carol"
balances "$dave"

step "Erin ($erin): a held deposit released, another refunded, a chargeback, its write-off and a confiscation"
held=$(uuid)
out=$(post /deposit/hold "{\"player_id\":$erin,\"funds\":$(funds 5000),\"provider\":$SKRILL,\"transaction_id\":\"$held\"}")
expect 200 "$out" "50.00 held for PRM review"
out=$(post /deposit/release "{\"player_id\":$erin,\"money_config\":$(euros),\"provider\":$SKRILL,\"transaction_id\":\"$held\"}")
expect 200 "$out" "PRM cleared it: 50.00 available"
refused=$(uuid)
out=$(post /deposit/hold "{\"player_id\":$erin,\"funds\":$(funds 2000),\"provider\":$SKRILL,\"transaction_id\":\"$refused\"}")
expect 200 "$out" "20.00 held"
out=$(post /deposit/refund "{\"player_id\":$erin,\"money_config\":$(euros),\"provider\":$SKRILL,\"transaction_id\":\"$refused\",\"reason_id\":$REFUNDED_CARD}")
expect 200 "$out" "PRM refunded it to the payer"
out=$(post /deposit/charge_back "{\"player_id\":$erin,\"funds\":$(funds 7000),\"provider\":$SKRILL,\"transaction_id\":\"$held\",\"provider_status\":\"chargeback\"}")
expect 200 "$out" "a 70.00 chargeback: 50.00 taken back, 20.00 becomes debt"
out=$(post /debt/write_off "{\"player_id\":$erin,\"money_config\":$(euros),\"idempotency_key\":\"story-$run-wo\",\"actor\":\"risk\",\"comment\":\"uncollectable\"}")
expect 200 "$out" "the house writes the 20.00 debt off"
out=$(post /deposit/approve "{\"player_id\":$erin,\"funds\":$(funds 1000),\"provider\":$SKRILL,\"transaction_id\":\"$(uuid)\"}")
expect 200 "$out" "10.00 deposited"
out=$(post /funds/confiscate "{\"player_id\":$erin,\"funds\":$(funds 500),\"from\":$FROM_AVAILABLE,\"idempotency_key\":\"story-$run-cf\",\"actor\":\"risk\",\"comment\":\"bonus abuse\"}")
expect 200 "$out" "5.00 confiscated from available"
out=$(post /funds/confiscate "{\"player_id\":$erin,\"funds\":$(funds 500),\"from\":$FROM_WITHHELD,\"idempotency_key\":\"story-$run-cf2\",\"actor\":\"risk\",\"comment\":\"no transaction\"}")
expect 400 "$out" "a withheld confiscation needs the withdrawal's transaction"
balances "$erin"

step "Reconciliation (chron/reconcile, every minute)"
# The job runs every minute: wait for a run that starts after the story's last posting.
runs() { service_logs | grep -c "\[ledger\] reconciled" || true; }
before=$(runs)
for _ in $(seq 1 75); do
  if [ "$(runs)" -gt "$before" ]; then
    break
  fi
  sleep 1
done
service_logs | grep "\[ledger\] reconciled\|violated" | tail -1

printf '\n\033[1;32mStory complete.\033[0m\n'
