# Load test: billing, end to end

`billing.js` is a k6 script that drives billing as players and staff do, with the payment providers played by
`tests/psp_emulator` and the real ledger behind billing. Each iteration is one fresh player (a random id from a
range of a trillion) and one **flow**, picked by weight:

| Flow (weight) | PspId | Steps |
| --- | --- | --- |
| `p2pay` (15) | 9 | deposit (USD → whole UAH) |
| `payplay` (15) | 16 | deposit (USD), then sometimes a USDT payout |
| `fourbill_pix` (15) | 13 | deposit (USD → BRL, rate from the PSP emulator's API), then sometimes a payout |
| `fourbill_mercado_pago` (10) | 17 | deposit (USD → ARS), then sometimes a payout |
| `payplace_iban` (15) | 18 | deposit (USD → UAH, KYC matched), then sometimes a payout to the same IBAN |
| `payplace_wallet` (10) | 20 | deposit (Apple Pay or Google Pay) |

A **deposit**: `POST /players/{id}/deposits`; the PSP emulator answers billing and sends its webhooks; the script
polls `GET /transactions/{uuid}` until the latest row is final (approved, or declined when the payment link says
`outcome=declined`), then polls the ledger's `GET /players/{id}/balances` until the credit shows (billing posts it
at least once, after its commit). A **payout** (`WITHDRAW_PERCENT` of approved deposits whose PSP pays out):
`POST /players/{id}/withdrawals`, the ledger's hold, staff's `POST /withdrawals/approve` (billing calls the PSP
inside the approval), the PSP's webhooks, billing's final row (paid, or declined by the PSP emulator's rule), and the
ledger's pending balance back to 0.

So a run covers billing's public and admin servers, its callbacks server under the providers' webhooks (signed,
repeated, retried), its calls to the providers, account_service and the exchange-rate API, its database, its
at-least-once postings to the ledger and its events (counted by the PSP emulator's fake account_service).

## Run it

On DigitalOcean (the k8s stack made the secret `billing-load` with the keys):

```sh
RATE=20 DURATION=3m examples/billing_service/tests/load/run.sh
kubectl -n billing delete job billing-load      # when done
```

On this machine, billing, the ledger, PostgreSQL, RabbitMQ and the PSP emulator in Docker:

```sh
examples/billing_service/tests/load/local.sh up
RATE=5 DURATION=1m examples/billing_service/tests/load/local.sh test
examples/billing_service/tests/load/local.sh down
```

Knobs (`-e` to k6, `env` in `job.yaml`): `RATE` (flows/s), `DURATION`, `RAMP` (30s), `PSPS` (a comma list of
flows), `WITHDRAW_PERCENT` (50), `P99_MS` (1000: a request over a second is critically bad), `SETTLE_P99_MS`
(5000: a payment end to end), `SETTLE_TIMEOUT_MS` (30000), `POLL_MS` (250), `DECLINE_PERCENT` (5: must match the
PSP emulator's), `PUBLIC_URL`, `ADMIN_URL`, `LEDGER_PUBLIC_URL`, `PSP_EMULATOR_URL`.

## Reading the summary

- **Checks**: every request's expected status, every flow's expected end (`p2pay deposit → approved`,
  `payplay payout → declined`) and every ledger step (`ledger: deposit credited`, `ledger: withdrawal held`,
  `ledger: payout paid`). `checks` must stay above 99 %; a failed check logs its request and answer and ends
  that flow.
- **`http_req_duration{op:...}`**: billing's latency per operation (and the ledger read's), p99 < `P99_MS`.
- **`deposit_settled_ms`**: the deposit request until billing shows it final, webhooks included (the PSP emulator
  waits 0.3–0.5 s before its first one and 0.15–0.35 s between them). **`withdrawal_settled_ms`**: staff's
  approval until the payout is final. **`ledger_settled_ms`**: billing's final row until the ledger shows it.
- **`PSP emulator stats`** (the teardown's log line): billing's calls to each provider by answer, every webhook by
  provider status and billing's answer (`processed (repeat) -> 400` is billing refusing a repeat, as it should),
  retries and give-ups, the webhooks' latency as the providers saw it, and billing's events by routing key.

## What it needs beyond the migrations

`seed.sql` (applied by `local.sh` and the k8s stack): Payplace's hints in USD. Every provider's deposit is
requested in the base currency, and the migrations seed Payplace's hints in UAH only.

## Results

The runs of 2026-12-16 on DigitalOcean, what limits billing and what the runs found:
`docs/HANDOVER.md`, "End-to-end and load test". In short: with boxpp's RabbitMQ publish race fixed (PR #28), billing
holds p99 < 1 s to ~20 flows/s (~140 requests/s) on staging and stays correct to 30; the ledger, both databases and the
PSP emulator are never the limit.
