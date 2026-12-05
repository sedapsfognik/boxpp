# Ledger Service — handover

This is a working double-entry ledger service, built on boxpp, meant to show two things at once:
how a real money domain looks on boxpp, and what the ledger library does once it runs as a
service. Everything here builds, tests and runs locally with Docker only.

## Ten minutes with it

```sh
docker build -f examples/ledger_service/docker/Dockerfile.builder -t ledger-service --progress=plain .
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local init
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local apply
examples/ledger_service/scripts/story.sh
```

The build runs the whole ledger test suite against a real PostgreSQL before an image exists. The
story script then walks through the service:

1. a deposit, and the same webhook again (one entry);
2. a P2P transfer, then a conflicting retry (409), an overdraft (422) and bad input (400);
3. a withdrawal requested over HTTP and paid by a RabbitMQ event;
4. a journal entry read back, and a reversal (and a second reversal, which is a no-op);
5. the reconciliation job's verdict.

Then read one path end to end, top to bottom:

1. `protocol/spec/service/LedgerService.yaml` — `http/admin/post/transfers`: the contract.
2. `protocol/spec/models/requests/Transfer.yaml` — what a valid request is (`Money` is a positive
   integer, `IdempotencyKey` 1–128 characters). boxpp rejects anything else with 400 before any
   code of ours runs.
3. `src/HttpAdminPostTransfers.cpp` — the whole handler: one template call.
4. `ledger/src/templates/other.cpp` (`p2pTransfer`) — the posting rule: which accounts, which amounts.
5. `ledger/src/engine/ledger.cpp` (`postCore`) — locks, idempotency, planner, postings, the
   `seq` guard.
6. `ledger/src/storage/postgres_storage.cpp` — the SQL, as typed sqlpp11 over tables generated
   from `db/ledger/schema.sql`.

## What each part brings

**boxpp** (the framework) — the service is 13 handler files and one wiring file:

- One YAML spec is the contract. Models, validation, routing, API-key auth, JSON, the C++ and
  TypeScript clients and the service skeleton are generated from it; the handler body holds
  business logic only.
- Resources by name (`http: [public, admin]`, `postgres: [ledger]`, `rabbitmq: [payments]`): the
  service refuses to start if the settings and the spec disagree.
- The same posting over HTTP and RabbitMQ (`DepositApproved` is the event twin of
  `POST /deposits`), and a scheduled job, each with its own handler macro.
- Database: dbmate migrations → a committed `schema.sql` snapshot (`tools/boxpp db snapshot`,
  checked by `tools/boxpp db check`) → sqlpp11 table classes generated at build time. A query
  that names a column the schema lacks doesn't compile.
- Local environment from the spec (Terraform), Docker-gated tests.

**ledger** (the library) — the money rules:

- Double entry: every entry is balanced transfers; balances are derived; journal tables are
  append-only (a database trigger enforces it).
- Idempotency on every posting (same key + same request = `already_posted`, different request =
  conflict), reversals at most once, accounts locked in id order with a `seq` guard.
- The chart of accounts and the templates of payments, poker, casino, tournaments and promotions;
  this service exposes the payments and P2P/adjustment templates.
- Reconciliation of invariants I1–I10, incremental from checkpoints.
- Tests: unit, per template, property-based, a differential test (PostgreSQL storage vs the
  in-memory oracle on random operation sequences) and concurrency tests (deadlocks, idempotency
  races, concurrent account creation).

## Decisions taken here (review them)

| Decision | Why | Alternative |
| --- | --- | --- |
| **The ledger runs on PostgreSQL**, its storage rewritten on boxpp's sqlpp11 stack | boxpp's way (generated tables, pooled connections); the MySQL C API storage was a separate stack | Keep MySQL (boxpp has a MySQL client too) |
| **The ledger is its own service with its own database** | One owner per database (boxpp's rule) | Embedded in account_service, sharing its MySQL — see the first open question |
| A refused payment event is **nacked, not requeued** | A refused posting (overdraft, conflict) won't succeed on retry; it needs a person | A dead-letter queue (not wired yet) |
| The service **refuses to start** if the database's catalog differs from the C++ chart | A posting would use ids the database disagrees on | Warn and continue |
| Reason codes are placeholders (1–5 in `src/Ledger.hpp`) | The reason → template table isn't signed off | The platform's `UpdateBalanceReason` values |
| Currencies: EUR, USD, GBP (`protocol/spec/enums/Currency.yaml`) | Enough to show multi-currency | The platform's list |
| API keys on both servers | boxpp's simplest auth, enough locally | JWT (boxpp supports it per endpoint) |

## Open questions

1. **How do account_service and the ledger stay consistent?** The ledger's design has
   `postInTransaction`: account_service writes its rows and the journal entry in one database
   transaction. With the ledger in its own PostgreSQL that is no longer possible. The options:
   - an outbox in account_service plus idempotent postings here (the API already supports it);
   - the ledger as a library inside account_service, on its database;
   - the ledger as the system of record, with account_service reading balances from it.

   This is the main architectural decision left.
2. **Reconciliation with several instances**: every instance runs `chron/reconcile`. That's
   harmless (it reads, and the checkpoints are idempotent) but wasteful; a lock or a single
   scheduler instance would fix it.
3. **Not done in the library** (from `ledger/README.md`):
   - the FX conversion template;
   - compensation for a rejected casino bet;
   - `WinLossFinalization`;
   - reason allow-lists per template;
   - per-service database users and grants;
   - metrics;
   - benchmarks on production-like hardware (the MySQL benchmark was not ported).
4. **Chart changes after go-live**: the seed is one migration generated from the C++ chart. Once
   it has run in production, a chart change has to be a new migration; the seed test should then
   compare against the cumulative migrations.
5. **Dead letters and alerting** for refused events and reconciliation violations (today: error
   logs).

## boxpp bugs this service found (fixed)

Building a real service on boxpp flushed out four framework bugs the demo never hit. All four are
fixed in boxpp and covered by this service's build and live run:

1. **CMake**: the generator command (`BOXPP_CLI`) and its dependencies were ordinary CMake
   variables. A project that adds boxpp with `add_subdirectory()`, as this one does, never saw
   them, and code generation failed. They are cache variables now.
2. **SQL tables**: sqlpp11's `ddl2cpp` silently dropped any table with a `CHECK … IN (…)`
   constraint (`ledger_account` had one). `boxpp sql-tables` now strips CHECK constraints from
   the dump first; they say nothing about the columns.
3. **Scheduler**: `runOnStart` jobs ran before `onInit()`, so the first reconciliation ran before
   the ledger existed. The scheduler now starts after `onInit()`.
4. **RabbitMQ**: a response published to an exchange nothing had declared (`ledger.events`) made
   the broker close the channel. The queue's consumer died silently, and the message, already
   posted, went back unacknowledged. boxpp now declares every response exchange at startup and
   logs a closed channel. (The redelivered message was harmless only because postings are
   idempotent.)

## Known boxpp limitation hit here

Two protocols can't be built in one CMake tree: `boxpp_generate_protocol()` creates fixed target
names (`service_protocol_validators`, …). So this service builds standalone, with its own Docker
image, instead of inside boxpp's main build. Prefixing the targets per protocol would lift it; that
changes boxpp's documented targets, so it's a decision of its own.

## Where to change what

| To… | Change |
| --- | --- |
| Add an endpoint | `LedgerService.yaml` + its models + `src/<Endpoint>.cpp` |
| Add or change a posting rule | `ledger/src/templates/*`, with a test in `ledger/tests/` |
| Change the schema | a new migration in `db/ledger/migrations`, then `tools/boxpp db snapshot examples/ledger_service` |
| Change the chart | `ledger/src/templates/chart.cpp`, then regenerate the seed (see `ledger/README.md`) |
