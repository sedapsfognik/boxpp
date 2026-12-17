# src — the ledger service's code

A generic double-entry ledger in C++20: the engine, the chart of accounts and the journal entry
operations of a poker, casino and payments platform, and the reconciliation of its invariants. It
implements the double-entry ledger decision record (2026-11-05); the appendices it cites (A, B, C, F)
are that record's.

Here it is the core of [`ledger_service`](../README.md), a boxpp service; `logic/` and `storage/` know
nothing about boxpp except its PostgreSQL stack (sqlpp11, the tables generated from the service's
schema snapshot).

## Layout

Paths are from the service's root (`examples/ledger_service`); `src/` is the include root
(`#include "logic/core/Catalog.hpp"`).

| Path | Contents |
| --- | --- |
| `src/service` | `LedgerService` (`LedgerService.hpp` and its `.cpp` files): what each endpoint does, the shell around the engine and the operations. |
| `src/triggers` | One handler per endpoint (`Http*`, `Rmq*`, `Chron*`), each calling one `LedgerService` method. |
| `src/logic/core` | The vocabulary, pure: `ProtocolTypes.hpp` (the protocol's enums and strong types by the ledger's names), `AsCents.hpp` (any amount, or what arithmetic on amounts gives, as a `Cents`), the results (`Result`, and `asResult`/`expectValid`; a storage call answers boxpp's `StorageResult`), the words for people (`TextForPeople.hpp`), the catalog (owner/ref/link types, account types, operations and what each allows, balance links; `check()` holds a journal entry against it before any I/O), the request hash, `JournalEntrySpec` with its `Planner` and `BalanceView`. |
| `src/storage/engine` | `Ledger` (post, postInTransaction, reverse, closeAccount, reads), one posting's steps (`detail/PostingRun`), and the storage port (`Storage`, `StorageReader`, `StorageTx`). |
| `src/storage` | `pg::PostgresStorage` (sqlpp11), its parts in `storage/detail/`. The in-memory storage, the differential tests' oracle, is test code: `tests/support/MemoryStorage.hpp`. |
| `src/logic/operations` | What every operation builds with (`Accounts.hpp`, `Links.hpp`, `Transfers.hpp`, `MoneyConfigs.hpp`, `JournalEntries.hpp`), the standard chart (`chart/`), and the operation modules: `payments` (namespaces `deposit`, `withdrawal`, `funds`, `debt`), `poker`, `casino`, `other` (`tournament`, `promo`, `compensation`, `payroll`, `p2p`, `managed`, `balance`, `currency`), each a `<Module>Operations.hpp` and one `<LedgerOperation>.cpp` per operation beside the module's helpers. Each function takes only the validated request of the operation it is named after and builds its journal entry: `deposit::approved(const DepositApproved&)`. The only code that knows about tables, hands, rounds or providers. |
| `src/service/reconcile` | Incremental invariant checks I1–I11 with checkpoints (I11: the catalog's balance links, e.g. rake points = rake × 10⁶). |
| `tests/` | GTest: unit, operation, property, differential (PostgreSQL vs in-memory) and concurrency tests; `CompatTest.cpp` covers the operations account_service performs today (`COMPATIBILITY.md`). `tests/support/` holds the helpers: values and models from JSON or fields (`TestValues.hpp`), the in-memory storage and ledger (`MemoryStorage.hpp`, `MemoryLedger.hpp`), the PostgreSQL test database (`PostgresTestDb.hpp`, `PostgresLedgerTest.hpp`), and `Scenario.hpp`, the random operation stream over every operation. |
| `tools/SeedSql.cpp` | Writes the catalog rows (the chart, the enum catalogs) into the migration. |

The schema is the service's: `db/ledger/migrations` (dbmate) and its snapshot `db/ledger/schema.sql`.

## Build and test

Built by the service's `CMakeLists.txt` (`ledger_core`, `ledger_postgres`, `ledger_tests`,
`ledger_seed_sql`), in Docker:

```sh
docker build -f examples/ledger_service/docker/Dockerfile.builder -t ledger-service --progress=plain .
```

The image's tester stage runs `ledger_tests` against a real PostgreSQL. Each PostgreSQL test creates
and drops a database `ledger_test_<pid>_<n>` with the migrations applied, so its user needs
`CREATEDB`. Connection via `LEDGER_TEST_POSTGRES_HOST/PORT/USER/PASSWORD` (default
`postgres@127.0.0.1:5432`); `LEDGER_TEST_POSTGRES=0` skips them, `LEDGER_TEST_POSTGRES_REQUIRED=1`
turns an unreachable database into a failure (the image sets it), and `LEDGER_TEST_KEEP_DB=1` keeps
the databases for inspection.

After changing the chart or a YAML enum, rewrite the migration's catalog rows (a test fails until
you do):

```sh
<build>/ledger_seed_sql db/ledger/migrations/20261214220000_ledger.sql   # from the service's root
```

The ids themselves are the service's spec enums (`protocol/spec/enums`: `AccountType`,
`LedgerOperation`, `OwnerType`, `AccountRefType`, `LinkType`, `MoneyType`, …). The library includes the
generated headers (`generated/cpp/enums/*.hpp`, namespace `ledger_api`) and never defines its own: a
new account type is a YAML value first, then its description in the chart.

Once a migration has run anywhere that matters, it is never edited: a chart change is a new
migration, and the seed test then compares against the chart as of that migration.

## Models in, models out

Every value the library takes and gives is a generated model or strong type of the service's
protocol (`protocol/spec`): an operation takes its request and builds a
`JournalEntryDraft` (with a planner, a `JournalEntrySpec`); the engine answers a `PostingOutcome`,
whose ancestor is the API's `Receipt`; the storage takes and returns `…Data` models
(`AccountData`, `JournalEntryData`, …), and the engine's reads hand them out by value. A model is
built from its `Fields` (`XValidator::create({.field = …})`), changed through `fields()`, and
narrowed back to an ancestor only with `XValidator::toAncestor()` (`AccountDataValidator::toAccount`).
`LedgerOptions` names the service the engine writes on every journal entry.

## How a posting works

Nothing in the library throws (boxpp's error model): an operation that can refuse returns
`Result<JournalEntrySpec>`, a posting a `PostingOutcome`, a read and the storage a
`boxpp::StorageResult` with a `boxpp::StorageErrorType` (boxpp's, `<boxpp/service/storage/StorageResult.hpp>`). sqlpp11's exceptions are caught at one boundary, boxpp's `guardedPostgres` (`<boxpp/service/storage/postgres/GuardedPostgres.hpp>`).

`Ledger::post(spec)`: validate against the catalog → resolve/lazily create every declared
account → `SELECT … FOR UPDATE` in id order → idempotency check (locking read; same key with a
different request = `IdempotencyConflict`) → run the operation's planner on the locked balances →
compute postings (`seq`, `balance_after`) → reject forbidden negatives / non-zero closes → insert
entry, links, transfers, postings → `UPDATE … WHERE seq = expected` → commit. Deadlocks are retried
by `post`; `postInTransaction` answers `RetryTransaction` so the caller retries its whole
transaction. A database that fails, or stays busy through every retry, is
`PostingResult::Unavailable` (nothing posted).

Operations that decide amounts under the lock use a **planner**: a function of the locked balances
that adds transfers (deposit repaying debt, a casino stake's split between the bonus deposit,
available and held winnings, a bonus settlement, drains on cashout). The planner's parameters go into `planner_input`, which is part of
the request hash.

When a planner leaves nothing to move (a lost casino round, a late bonus settle with no allowance
left, an empty flush), the outcome is `PostingResult::NothingToPost` and no entry is written; accounts
the draft closes are closed if they are already empty (a tournament whose prizes emptied its pool),
and only then does the call commit. A spec without a planner and without transfers is `Invalid`.

## PostgreSQL

The storage was first written for MySQL (the MySQL C API); this copy runs on PostgreSQL:

- Typed sqlpp11 queries over tables generated from the committed schema snapshot: a query that
  names a column the schema doesn't have doesn't compile.
- Unsigned ids are `BIGINT`/`INTEGER`; the account status is its `AccountStatus` number (`INTEGER` with a `CHECK`); metadata is `JSONB`.
- Append-only (invariant I6) is one plpgsql trigger function on the journal tables.
- A failed statement aborts a PostgreSQL transaction, but the engine reads after a duplicate
  idempotency key: the entry insert is `ON CONFLICT DO NOTHING`, so a duplicate inserts nothing
  and fails nothing (no savepoint: two round trips fewer while the accounts are locked).
- A posting's balance updates are one statement (`UPDATE … FROM (VALUES …)`, each row guarded by
  its seq), not one per account. On a managed database every statement under the locks is a
  network round trip, and the round trips, not the database's CPU, set how often a busy account
  can be posted to.
- Reconciliation reads and saves checkpoints a batch of accounts at a time and reads postings only
  for the accounts that moved since their checkpoint: a few round trips per batch.
- Deadlocks (`40P01`) and serialization failures (`40001`) become a `Retryable` failure, a unique
  violation a `Duplicate` one (`boxpp::StorageErrorType`).
- A posting waits at most 500 ms for an account another posting holds (`SET LOCAL lock_timeout`
  in the `BEGIN`, one round trip): a request over a second is critically bad, so a lock timeout
  answers `Unavailable` for the item at once instead of retrying and queueing again.
- Text compares byte-wise, so refs and idempotency keys that differ in case or trailing spaces are
  different (what `utf8mb4_0900_bin` did in MySQL).

## Differences from the first draft of the proposal (reflected in it)

- `ledger_journal_entry.request_hash` added (idempotency conflict detection).
- Owner type `pool` added for `tournament_pool` (players' money held collectively, not the house's).
- `house_fx_position` takes no ref: the currency is already in the money config.
- `house_fee_income` allows negative (a tournament fee refund may hit a shard before the fee did).

## Not done yet

- Rejected-casino-bet compensation, `WinLossFinalization` as its own reason (today a hand's
  `left_table`), and `PokerHandSettled` (23) from the game server's player-to-player transfers.
- Reason allow-lists per operation (`Catalog::restrictReasons`) with the real `UpdateBalanceReason`
  values: the catalog accepts any reason until the reason → operation table is signed off.
- Per-service DB users/grants, metrics.
- Benchmarks on production-like hardware and data volume (the MySQL benchmark was not ported).
