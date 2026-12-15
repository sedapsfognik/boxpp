# billing_service

Deposits, withdrawals and fourteen payment-provider integrations, moved out of the poker platform's
account_service into a boxpp service, with every balance effect booked in the ledger
(`examples/ledger_service`) through its generated client.

```
players ─▶ gateway ─API key─▶ billing ──generated clients──▶ ledger_service
backoffice ──────API key────▶ billing ──generated clients──▶ the providers' APIs
providers ──signed webhooks─▶ billing ──generated client───▶ account_service (player data)
                              billing ──RabbitMQ events────▶ account_service (promo, notifications)
```

- **Why it is built this way**: `docs/DESIGN.md`.
- **What was decided along the way, and what is open**: `docs/HANDOVER.md`.
- **How a provider was ported, and how to add one**: `docs/PORTING_GUIDE.md`.
- **Today's code it replaces, described**: `docs/source-notes/`.

## Run it

```sh
docker build -f examples/billing_service/docker/Dockerfile.builder -t billing-service --progress=plain .
```

Then `billing_service config/settings.example.json` (billing's `BillingSettings`, flat: the resources'
keys `public_http`, `billing_postgres`, `events_rmq`…, where the ledger, account_service and the exchange-rate
API are, rates, limits, the PSPs) with PostgreSQL
(`db/billing/migrations`, dbmate), RabbitMQ, the ledger and account_service reachable.

| Port | Server | Who calls it |
| --- | --- | --- |
| 9280 | `public` | the gateway, for the player (`/players/{player_id}/deposits`, …) |
| 9281 | `admin` | backoffice, the PRM and support bots, the fiscal processor |
| 9282 | `callbacks` | the payment providers |

## The known-issues list

```sh
grep -rn "TODO(billing)" examples/billing_service/src examples/billing_service/protocol
```

Every bug of today's code that the port keeps, and every place it deliberately behaves differently, is
marked there with the old code's file:line.
