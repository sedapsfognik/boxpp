# Ledger Service

A double-entry ledger as a service, built on boxpp. It is the second boxpp example, next to
[`demo_service`](../demo_service): where the demo shows every transport once, this one shows a real
domain — money — carried by boxpp end to end.

- **Every money movement is a journal entry** of balanced transfers between accounts. Balances are
  derived from postings; entries are append-only; a mistake is corrected by a reversal, never an edit.
- **Every posting is idempotent.** Repeating a request returns the first entry (`already_posted`);
  the same key with a different request is a conflict (409). A webhook delivered twice and its
  RabbitMQ event are one entry.
- **The ledger refuses what would break it**: an overdraft, a closed account, a reversal of a
  reversal (422) — and a scheduled job re-checks its invariants every minute.

```
            HTTP  admin :9181 ─┐                      ┌─ ledger/ (the engine)
 POST /deposits, /withdrawals… │   ┌──────────────┐   │   templates → JournalEntrySpec
            HTTP public :9180 ─┼──▶│ src/ handlers ├──▶│   Ledger::post / reverse
   GET balances, entries       │   └──────────────┘   │   PostgresStorage (sqlpp11)
 RabbitMQ payments.events ─────┘          │           └──────────┬───────────────
   deposit_approved, withdrawal_paid      │                      ▼
                         ledger.events ◀──┘ EntryPosted   PostgreSQL `ledger`
                          chron/reconcile ─▶ Reconciler    db/ledger/migrations
```

## What's where

| Path | What it is |
| --- | --- |
| `protocol/spec/service/LedgerService.yaml` | The service: resources and every endpoint — the contract, read top to bottom |
| `protocol/spec/{models,types,enums}` | Requests, responses, payment events; `PlayerId`, `Money`, `IdempotencyKey`; `Currency` |
| `src/*.cpp` | One handler per endpoint: the business call only (auth, validation, JSON, logging are boxpp's) |
| `src/Ledger.cpp` | The ledger inside the service: built over boxpp's PostgreSQL pool, outcomes → HTTP/RabbitMQ answers |
| `ledger/` | The ledger library: engine, chart, templates, reconciliation, PostgreSQL storage — [its README](ledger/README.md) |
| `db/ledger/` | dbmate migrations and the committed schema snapshot the storage's sqlpp11 tables are generated from |
| `infra/local/main.tf` | Terraform: PostgreSQL, RabbitMQ, migrations and the service, from the spec's `resources:` |
| `scripts/story.sh` | A walk through the ledger against the running service |
| `HANDOVER.md` | For the team taking it over: what's decided, what's not, where to start |

## Run it

Docker is the only prerequisite. From the boxpp repository root:

```sh
docker build -f examples/ledger_service/docker/Dockerfile.builder -t ledger-service --progress=plain .
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local init
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local apply
examples/ledger_service/scripts/story.sh
```

The build runs the ledger's tests against a real PostgreSQL (unit, template, property, the
PostgreSQL-vs-in-memory differential test and the concurrency tests); the image exists only when
they pass. `apply` starts PostgreSQL and RabbitMQ, applies `db/ledger/migrations` and runs the
service on `:9180` (public) and `:9181` (admin). It runs next to the demo's environment.

## The API

Amounts are integers in minor units (cents). Both servers want `X-API-Key` (the local keys are in
`infra/local/main.tf`), except `GET /health`.

```sh
curl -s -X POST localhost:9181/deposits -H 'X-API-Key: secret-api-key-change-in-production' \
  -H 'Content-Type: application/json' \
  -d '{"player":1,"currency":"EUR","amount":10000,"provider":"stripe","transaction":"5f0c…"}'
# {"result":"posted","entry":1,"balances":[{"account":"player_available/1/EUR",…,"balance":10000},
#                                           {"account":"provider_clearing/0/EUR/stripe",…,"balance":-10000}]}

curl -s localhost:9180/players/1/balances -H 'X-API-Key: public-api-key-change-in-production'
curl -s localhost:9180/entries/1 -H 'X-API-Key: public-api-key-change-in-production'
```

| Endpoint | Posts |
| --- | --- |
| `POST /deposits` | provider → player (repays debt first) |
| `POST /withdrawals` | available → pending withdrawal |
| `POST /withdrawals/paid` | pending → provider (`fee_to_house` stays with the house) |
| `POST /withdrawals/returned` | pending → available |
| `POST /transfers` | player → player |
| `POST /adjustments` | staff correction against `manual_adjustment` (actor and comment required) |
| `POST /reversals` | the mirror image of an entry, at most once |
| RabbitMQ `deposit_approved`, `withdrawal_paid` | the same postings as their HTTP twins; an `EntryPosted` goes to `ledger.events` |

Answers: 200 `Receipt` (`posted`, or `already_posted` for a repeat), 400 invalid request, 409
idempotency conflict, 422 refused by the ledger, 503 database busy or down.

## Changing it

- **A new endpoint**: add its key to `LedgerService.yaml`, its models under `protocol/spec`, and
  `src/<EndpointHeader>.cpp` with the handler macro. The build generates the rest.
- **A new posting rule**: a template in `ledger/src/templates/`, with its test in `ledger/tests/`.
- **A schema change**: a new file in `db/ledger/migrations` (`tools/boxpp db new examples/ledger_service ledger <name>`),
  then `tools/boxpp db snapshot examples/ledger_service` and commit `schema.sql` with it.
