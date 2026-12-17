# PSP emulator

Fake payment service providers for billing's end-to-end and load tests: billing's real integrations
(`src/billing/psps/`) call them through their generated clients and signing transports, and they answer and
send signed webhooks the way the real providers do, so a test exercises billing's whole path — the
provider call, the webhook's signature check, the status rows, the ledger postings, the events — with no
provider sandbox. One process also fakes the rest of the platform billing calls: account_service's private
API (whose endpoints don't exist yet, `docs/HANDOVER.md` D6), the exchange-rate API, and account_service's
side of billing's events.

Python 3.12, aiohttp; one module per provider in `psp_emulator/`, its docstring the wire contract it implements
(read from billing's code, file:line in billing's own `docs/requests/`).

| Provider | PspIds | Deposit | Payout | Signature billing checks |
| --- | --- | --- | --- | --- |
| P2Pay (`p2pay.py`) | 9 | search request → webhooks `AWAIT_FIAT_SENT`, `AWAIT_FIAT_RECEIVED`, `DONE` / `CANCELED` | — (billing has none) | ECDSA P-256/SHA-256 over the `data` text, DER, base64 |
| Payplay (`payplay.py`) | 16 | crypto top-up → `INIT`, `OPEN`, `COMPLETE` (a decline is `DECLINED`, which billing refuses) | `PENDING_WITHDRAWAL`, `COMPLETE` / `DECLINED` | HMAC-SHA256 hex over the compact body, `/` as `\/` |
| FourBill (`fourbill.py`) | 13 Pix, 17 Mercado Pago | create → GET nudges; billing reads `/transaction/find`: 10 pending, 1 success / 3 cancelled | pay → nudges: 10, 1 / 2 failed | none on webhooks; the PSP emulator checks billing's MD5 `auth` on every call |
| Payplace (`payplace.py`) | 18 IBAN, 20 Apple/Google Pay | payment invoice → `process_pending`, `processed` / `process_failed`, the customer echoed for billing's KYC match | IBAN payout invoice, same statuses | base64(SHA-1(key + raw body + key)) in `x-signature` |
| account_service (`fake_platform.py`) | — | profile (KYC, a Ukrainian traffic country) and a limit check that allows everything | | `x-auth-token` |
| exchange-rate API (`fake_platform.py`) | — | `/v1/latest` from fixed rates (BRL and ARS have no fixed rate in billing) | | `access_key` |

Not emulated: the archived providers (InterKassa, GumBallPay, Kvitum, MonoFop/CastaPay, UnityFinance, InsideEx,
InternalCrypto) and Payplace Card (19, archived; its holds are a chron poll of GET invoice, capture and void).
The Test (6) and Internal (7) providers are billing's own and need no PSP emulator.

## How it behaves

- Every payment completes by itself: the PSP emulator answers billing's call first, then after
  `behaviour.webhook_delay_ms` (+ jitter) sends the provider's statuses, `step_delay_ms` apart. Webhooks are
  never sent before the answer: billing writes the row a webhook needs only after the provider answered,
  and a payout's call runs inside billing's approval transaction, which holds the payment's lock.
- A 5xx or a broken connection is retried with a doubling backoff (`behaviour.retry`), as providers do.
- `decline_percent` of payments end declined and `duplicate_percent` get their final webhook twice (billing
  must refuse the repeat): both are picked by the payment's id (`outcome.py`), and a deposit's payment link
  says `outcome=approved|declined`, so the load test knows what to expect.
- `intermediate_statuses` (true, or per provider) sends the pending statuses. FourBill's pending nudge hits
  billing's kept bug 7 (`FourBillDepositWebhook.cpp`: after a pending row the BRL/ARS fee is taken as USD;
  Mercado Pago's credit becomes negative and never reaches the ledger), so the load test turns it off for
  FourBill; turn it on to reproduce.
- `GET /stats`: billing's calls by provider and status, every webhook by status and billing's answer, their
  latency, retries, give-ups, and the events account_service received. `GET /health`.

## Settings

One JSON file, `python -m psp_emulator <settings.json>` (`/config/settings.json` in the image). `psps` is billing's
own `BillingSettings.psps` block, so both sides read the same keys and URLs: `tests/load/psps.json.tftpl` is
rendered once for both (by `tests/load/local_settings.py` locally, by Terraform on DigitalOcean). The rest:

```json
{
  "port": 9300,
  "billing_callbacks": "http://billing-service:9282",
  "public_url": "http://psp-emulator:9300",
  "account_service_api_key": "…", "exchange_rates_api_key": "…",
  "p2pay_private_key": "-----BEGIN PRIVATE KEY-----…",
  "psps": { "p2pay": {…}, "payplay": {…}, "fourbill": {…}, "payplace": {…} },
  "behaviour": {"webhook_delay_ms": 300, "decline_percent": 5, "intermediate_statuses": {"fourbill": false}},
  "events": {"url": "amqp://guest:guest@rabbitmq:5672/", "exchange": "billing"}
}
```

Billing's settings point each provider's base URL at `<psp-emulator>/<provider>` (Payplace's at
`<psp-emulator>/payplace/api`), `account_service` at `<psp-emulator>/account` and `exchange_rates` at
`<psp-emulator>/exchange`.

It keeps payments in memory (FourBill's find must reach the process that created the payment): run one
replica.

## Build and test

```sh
docker build -t psp-emulator examples/billing_service/tests/psp_emulator
```

The image's tester stage runs `tests/test_signing.py`: every signature on billing's own test vectors
(`tests/*Test.cpp`), so what the PSP emulator signs is what billing verifies. `tests/load/local.sh` runs it with
billing and the ledger on this machine; `tests/load/README.md` on DigitalOcean.
