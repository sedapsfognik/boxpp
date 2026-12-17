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
 POST /deposit/approve, …     │   ┌──────────────┐   │   operations → JournalEntrySpec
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
| [`docs/`](docs/README.md) | **The specification for people**: how the ledger works, the catalogue, every operation with the rows it writes (generated from the running service), the API, how to change it |
| `protocol/spec/service/LedgerService.yaml` | The service: resources and every endpoint — the contract, read top to bottom |
| `protocol/spec/{models,types,enums}` | Requests, responses, payment events; `PlayerId`, `Cents`, `IdempotencyKey`; `Currency` |
| `src/<Endpoint>.cpp` | One handler per endpoint: one call of the service, its answer (auth, validation, JSON, logging are boxpp's) |
| `src/service/LedgerService.hpp` | The service class (over the generated `LedgerServiceBase`), the one entry point to the business logic: one method per operation, the engine built over boxpp's PostgreSQL pools in its constructor (`onInit()` checks the chart against the database before anything is served), outcomes as Receipts / `boxpp::ServiceResult`s; its methods by area in `src/service/LedgerService<Area>.cpp` |
| `src/` | `service/` (LedgerService, reconciliation), `triggers/` (one handler per endpoint), `storage/` (the engine and PostgreSQL), `logic/` (core, chart, operations) — [its README](src/README.md) |
| `tests/` | The ledger's tests (`ledger_tests`), their helpers in `tests/support/` |
| `tools/SeedSql.cpp` | `ledger_seed_sql`: writes the catalog rows into the migration |
| `db/ledger/` | dbmate migrations and the committed schema snapshot the storage's sqlpp11 tables are generated from |
| `infra/local/main.tf` | Terraform: PostgreSQL, RabbitMQ, migrations and the service, from the spec's `resources:` |
| `scripts/story.sh` | A walk through the ledger against the running service |
| `COMPATIBILITY.md` | Every balance operation of account_service, reason by reason, and its endpoint here |
| `HANDOVER.md` | For the team taking it over: what's decided, what's not, where to start |

## Run it

Docker is the only prerequisite. From the boxpp repository root:

```sh
docker build -f examples/ledger_service/docker/Dockerfile.builder -t ledger-service --progress=plain .
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local init
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local apply
examples/ledger_service/scripts/story.sh
```

The build runs the ledger's tests against a real PostgreSQL (unit, operation, property, the
PostgreSQL-vs-in-memory differential test and the concurrency tests); the image exists only when
they pass. `apply` starts PostgreSQL and RabbitMQ, applies `db/ledger/migrations` and runs the
service on `:9180` (public) and `:9181` (admin). It runs next to the demo's environment.

## The API

Everything on the wire is a number or an enum, so the generated clients (C++, TypeScript) catch a
wrong value at compile time; strings are only ids (idempotency keys, refs) and free text (actor,
comment). Amounts are integers in minor units (cents). Both servers want `x-api-key` (the local keys
are in `infra/local/main.tf`), except `GET /health`.

| Enum (`protocol/spec/enums`) | Numbers |
| --- | --- |
| `Currency` | ISO 4217 numeric codes (EUR 978, USD 840, GBP 826, …); the platform's other currencies from 2001 (TournamentChip 2001, PlayMoneyChip 2002, CastaCoin 2003, USDT 2004) |
| `Funds`, `MoneyConfig` (models) | Every amount: money type + currency + `amount` in cents; a kind of money without an amount: money type + currency. Never one without the other |
| `PspId`, `UpdateBalanceReason`, `MoneyType` | The platform's own numbers |
| `AccountType`, `LedgerOperation`, `OwnerType`, `AccountRefType`, `LinkType` | The ledger's chart: defined here, used by the ledger library through the generated enums |
| `PostingResult` | Posted 1, AlreadyPosted 2, NothingToPost 3; the rest are refusals. Each item's Receipt carries one |
| `AccountStatus` | Open 1, Closed 2: whether an account takes postings (its `status` in a balance) |
| `MoneyType` non-cash money types | Allowance 1001, BonusSlot 1002, RakePoints* 1003–1007 (participation rake, 10⁶ points per minor unit) |

```sh
curl -s -X POST localhost:9181/deposit/approve -H 'x-api-key: secret-api-key-change-in-production' \
  -H 'content-type: application/json' \
  -d '{"player_id":1,"funds":{"money_type_id":1,"currency_id":978,"amount":10000},"provider":1,"transaction_id":"5f0c…"}'
# {"result":1,"journal_entry_id":1,"balances":[
#   {"money_type_id":1,"currency_id":978,"type_id":1,"owner_id":1,"ref":"","balance":10000,"status_id":1},
#   {"money_type_id":1,"currency_id":978,"type_id":70,"owner_id":0,"ref":"Skrill","balance":-10000,…}]}

curl -s localhost:9180/players/1/balances -H 'x-api-key: public-api-key-change-in-production'
curl -s localhost:9180/players/1/withdrawal_revision -H 'x-api-key: public-api-key-change-in-production'
curl -s localhost:9180/entries/1 -H 'x-api-key: public-api-key-change-in-production'
```

Each endpoint is named after the operation it posts, in the same words: the path is the operation in
the present (`/deposit/approve`), the request and the operation in the past (`DepositApproved`), the
ledger function the words after the area (`deposit::approved`).

| Endpoint | Posts |
| --- | --- |
| `POST /deposit/approve` | provider → player (repays debt first) |
| `POST /deposit/hold`, `/deposit/release`, `/deposit/refund` | a deposit held for PRM review, then released to the player (debt first) or refunded to the payer |
| `POST /deposit/charge_back` | the payer reversed a deposit: what the player has goes back, the rest becomes `player_debt` |
| `POST /withdrawal/request` | available → pending withdrawal |
| `POST /withdrawal/pay` | pending → provider (`fee_to_house` stays with the house) |
| `POST /withdrawal/return` | pending → available (the body's `reason` says why) |
| `POST /withdrawal/withhold` | pending → withheld (a PRM decline: still the player's, terminal) |
| `POST /funds/confiscate`, `/debt/write_off` | money taken for good; debt the house forgives (actor and comment required) |
| `POST /p2p/transfer` | player → player |
| `POST /balance/adjust` | staff correction against `house_manual_adjustment` (actor, comment and reason required) |
| `POST /entry/reverse` | the mirror image of an entry, at most once (with a reason) |
| RabbitMQ `deposit_approved`, `withdrawal_paid` | the same models and postings as their HTTP twins; an `EntryPosted` goes to `ledger.events` |

The rest of the admin server covers every other balance operation the platform performs today, so
account_service can hand them to the ledger — [COMPATIBILITY.md](COMPATIBILITY.md) maps every
`UpdateBalanceReason` to its endpoint:

| Endpoints | Posts |
| --- | --- |
| `/poker/waitlist/{reserve,return}`, `/poker/buy_in`, `/poker/cash_out`, `/poker/restore` | waitlist, buy-ins and rebuys, seating from a waitlist entry (with the rejoin rule), full and partial cashouts, crash restores |
| `/poker/hand_nets/settle` | a hand from per-player nets, the rake and participation: one entry, losers' chips to winners, rake to the house, participation rake exactly as rake points |
| `/poker/rakeback/pay` | rakeback to available or a table |
| `/tournament/{buy_in,cash_out,refund,prize/award,close}` | a real prize pool and fee, chips from an issuer, rebuys, refunds, prizes with overlay, the close |
| `/casino/{bet/place,win/pay,roll_back}` | stakes (partial for wagering bets), wins (0 posts nothing), rollbacks over several callbacks |
| `/casino/deposit/{reserve,release}`, `/casino/bonus/{activate,win/hold,settle}` | the casino bonus wallet: principal, held winnings, cash-out allowance |
| `/promo/credit`, `/compensation/pay`, `/payroll/pay`, `/managed/{top_up,flush}`, `/balance/open`, `/currency/convert` | bonuses and prizes (to available or a table), compensation, pay, managed players, starting grants, FX |

Every posting endpoint takes a JSON list of its operation (a batch; one operation is a list of
one) and answers 207 Multi-Status with a list of `Receipt`s in the same order, each its item's status. Items are independent: each is
posted on its own, and its `Receipt` says what happened — `Posted`, `AlreadyPosted` for a repeat,
`NothingToPost` when the balances leave nothing to move (a lost casino round), or a refusal
(`InsufficientFunds`, `AccountClosed`, `PreconditionFailed`, `IdempotencyConflict`, `Invalid`,
`Unavailable`: nothing posted for that item; retrying it is safe) with its `error`. A body that
isn't a list of valid operations is a 400 for the whole request, and nothing is posted. Handlers hold no try/catch and no validation: the body is already a
valid model, nothing in the ledger throws (every outcome is a value), and each handler is one line,
`return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::depositApproved));`: the
service posts each item's operation (`deposit::approved(request)`) and answers its Receipt.

## Changing it

- **A new endpoint**: add its key to `LedgerService.yaml`, its models under `protocol/spec`, its method
  on `LedgerService`, and `src/<EndpointHeader>.cpp` with the handler macro calling it. The build
  generates the rest.
- **A new posting rule**: an operation in `src/service/<LedgerOperation>.cpp` (`LedgerService::plan<LedgerOperation>`, a pure static member beside the method that posts it), with its test in `tests/`.
- **A schema change**: a new file in `db/ledger/migrations` (`tools/boxpp db new examples/ledger_service ledger <name>`),
  then `tools/boxpp db snapshot examples/ledger_service` and commit `schema.sql` with it.
