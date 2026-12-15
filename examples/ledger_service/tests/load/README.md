# Load test: every ledger operation

`operations.js` is a k6 script that posts every operation of the admin server and reads the public
one. Each iteration runs one **flow**: a chain of postings that depend on each other, for fresh
players (random ids from a range of a trillion) with fresh transactions, refs and idempotency keys.
Flows are picked by weight, so casino rounds and deposits dominate and staff operations are rare.
The first twelve iterations run each flow once, so even a short run covers every endpoint.

The flows port `scripts/story.sh` and `docs/examples/story.py`.

| Flow (weight) | Operations, in order | Endpoints |
| --- | --- | --- |
| `casino_rounds` (30) | a deposit, then 1–5 rounds: stake, win (half of them 0: nothing to post) | `/deposit/approve`, `/casino/bet/place`, `/casino/win/pay` |
| `deposit` (20) | a deposit (some with `house_absorbed_fee`), sometimes the webhook again (already posted), the entry read back | `/deposit/approve`, `GET /entries/{id}`, `GET /players/{id}/balances` |
| `withdrawal_paid` (10) | deposit, P2P to a second player, withdrawal requested, paid (fee to the house, tax) | `/deposit/approve`, `/p2p/transfer`, `/withdrawal/request`, `/withdrawal/pay`, `GET /players/{id}/withdrawal_revision` |
| `poker_cash` (8) | two players: a waitlist entry reserved and returned, a buy-in, a seat from a waitlist entry, two hands (the second empties one player, who leaves), rakeback to available and to the table, a KickStarter promo to the table, a rebuy, partial and full cash out; crash restores of a table and of a waitlist entry | `/poker/waitlist/reserve`, `/poker/waitlist/return`, `/poker/buy_in`, `/poker/hand_nets/settle`, `/poker/rakeback/pay`, `/promo/credit`, `/poker/cash_out`, `/poker/restore` |
| `casino_bonus` (5) | the wallet v2: a deposit reserved, a fixed bonus activated on it, a bet and a win owned by it, a poker win held, settled (completed), a late settle; a freespin bonus activated, a win, cancelled, a win after the cancel; a reservation released | `/casino/deposit/reserve`, `/casino/bonus/activate`, `/casino/bet/place`, `/casino/win/pay`, `/casino/bonus/win/hold`, `/casino/bonus/settle`, `/casino/deposit/release` |
| `held_deposit` (4) | a deposit held and released, another held and refunded, the first spent in part and charged back (the rest becomes debt), the debt written off | `/deposit/hold`, `/deposit/release`, `/deposit/refund`, `/casino/bet/place`, `/deposit/charge_back`, `/debt/write_off` |
| `promo_payroll` (4) | a sign-up promo spent by a partial wagering bet, a compensation reversed (and the reversal repeated: already posted), payroll paid and partly taken back | `/promo/credit`, `/casino/bet/place`, `/compensation/pay`, `/entry/reverse`, `/payroll/pay` |
| `tournament` (3) | three registrations (one from a waitlist entry), a refund, a rebuy, a hand in chips that knocks one player out, the winner's chips burned, two prizes, the close (the pool's rest to the house); a freeroll with an overlay prize, closed with nothing left | `/tournament/buy_in`, `/poker/waitlist/reserve`, `/tournament/refund`, `/poker/hand_nets/settle`, `/tournament/cash_out`, `/tournament/prize/award`, `/tournament/close` |
| `withdrawal_declined` (3) | a withdrawal returned, one withheld and confiscated, one confiscated from pending, a confiscation from available | `/withdrawal/request`, `/withdrawal/return`, `/withdrawal/withhold`, `/funds/confiscate` (all three `from`s) |
| `casino_rollback` (2) | a stake and a win rolled back after a withdrawal request took the money: the rest becomes debt, written off | `/casino/roll_back`, `/withdrawal/request`, `/debt/write_off` |
| `managed` (2) | a managed player topped up, a round, flushed | `/managed/top_up`, `/casino/bet/place`, `/casino/win/pay`, `/managed/flush` |
| `admin_balance` (2) | a play-money grant and a presaved balance, manual adjustments up and down, a currency conversion | `/balance/open`, `/balance/adjust`, `/currency/convert` |

That is every `http/admin/post/...` key of `protocol/spec/service/LedgerService.yaml` (41
endpoints) and every public read, `GET /health` included (once, in `setup`). Not covered here: the
RabbitMQ `payments` events (`deposit_approved`, `withdrawal_paid`), which post the same operations
as `/deposit/approve` and `/withdrawal/pay` but need a publisher, not HTTP; and the
`chron/reconcile` job, which has no endpoint.

## Run it

The Job reads the keys from the secret `ledger-load` (keys `admin` and `public`). To (re)make it
without printing a key, from the repository root:

```sh
kubectl -n ledger delete secret ledger-load --ignore-not-found
tools/boxpp-terraform -chdir=examples/ledger_service/infra/digitalocean/k8s output -json api_keys | python3 -c '
import json, sys
k = json.load(sys.stdin)
print(json.dumps({"apiVersion": "v1", "kind": "Secret", "metadata": {"name": "ledger-load", "namespace": "ledger"},
                  "type": "Opaque", "stringData": {"admin": k["admin"], "public": k["public"]}}))' | kubectl create -f -
```

Then:

```sh
RATE=50 DURATION=3m examples/ledger_service/tests/load/run.sh    # flows/s at the plateau, plateau length
kubectl -n ledger delete job ledger-load-ops                    # when done
```

`run.sh` recreates the ConfigMap `ledger-load-ops` from `operations.js`, replaces any previous Job
`ledger-load-ops`, starts it and follows its log to the summary. The scenario is a
`ramping-arrival-rate`: 30 s up to `RATE`, `DURATION` at it, 30 s down. A flow is 1–25 requests,
so the request rate is several times `RATE` (about 7× with the default mix).

Other knobs (`-e` to k6, or `env` in `job.yaml`): `RAMP` (30s), `P99_MS` (1000: a request over a second is critically bad; the per-operation
latency threshold), `VUS` / `MAX_VUS` (2×/10× `RATE`), `LOG_FAILURES` (20 per VU),
`ADMIN_URL` / `PUBLIC_URL` (the in-cluster service). Locally:
`k6 run -e ADMIN_URL=http://localhost:9181 -e PUBLIC_URL=http://localhost:9180 -e ADMIN_KEY=... -e PUBLIC_KEY=... -e RATE=2 -e DURATION=1m operations.js`.

## Reading the summary

- **Checks**: one per posting, named `<endpoint> → <expected result>` (`/casino/win/pay →
  nothing_to_post`, `/entry/reverse → already_posted`): the answer was 207 and the receipt's
  `result` was the expected one. A failed check shows its pass/fail counts, and the log has the
  request body and the answer (up to `LOG_FAILURES` per VU); the flow stops there, since its next
  steps depend on that posting. `checks` must stay above 99 %.
- **`http_req_duration{op:...}`**: the latency of each operation (avg, median, p95, p99, max),
  with a ✓/✗ against `p(99)<P99_MS`. Reads are tagged `/players/balances`,
  `/players/withdrawal_revision`, `/entries` and `/health`.
- **`http_reqs{op:...}`**: how many requests each operation got; its threshold `count>0` fails
  the run when an operation was never posted, so a missing ✓ there is a coverage gap.
- `iteration_duration` is a whole flow; `iterations` the number of flows run.
