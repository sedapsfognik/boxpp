# ledger_service

A double-entry ledger as a boxpp service: HTTP `public` (reads) and `admin` (postings), RabbitMQ
`payments` (payment events in, `EntryPosted` out), `chron/reconcile`, PostgreSQL `ledger`. The spec
is `protocol/spec/service/LedgerService.yaml`; handlers are `src/<EndpointHeaderName>.cpp`;
`src/service/LedgerService.hpp` is the service class over the generated `LedgerServiceBase`, the one entry
point to the business logic: it holds the engine as members (built in its constructor from the `LedgerSettings` `main()` read — `boxpp::runService<LedgerService>`:
the settings JSON is that one model, flat, its resources' keys `<name>_<kind>` from the generated `LedgerServiceSettingsBase`;
`onInit()` only checks the chart against the database; no globals), has
one method per operation (each in its own `src/service/<Operation>.cpp`) and turns outcomes into
Receipts and `boxpp::ServiceResult`s. The code is under `src/` (`src/README.md`): `service/`, `triggers/`, `storage/` (the engine among it) and `logic/`; its tests in `tests/`.
`README.md` is the tour, `HANDOVER.md` the decisions and open questions, `COMPATIBILITY.md` the
map from every platform balance operation (`UpdateBalanceReason`) to its endpoint — keep it in
step when an endpoint or operation changes.

## Building

The demo's rules apply (`examples/demo_service/CLAUDE.md`, "Building"): Docker only, from the
repository root, the log live in a visible terminal tab, never piped or redirected, colour kept,
tests always built and run in the `tester` stage.

```sh
docker build -f examples/ledger_service/docker/Dockerfile.builder -t ledger-service --progress=plain .
```

It builds standalone (`cmake -S examples/ledger_service`), not inside boxpp's main build:
`boxpp_generate_protocol()`'s target names are global, so two protocols can't share a tree.

## Local environment

```sh
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local init     # once
tools/boxpp-terraform -chdir=examples/ledger_service/infra/local apply -auto-approve
examples/ledger_service/scripts/story.sh                                    # the live walk-through
```

| Port | What |
| --- | --- |
| 9180 | HTTP `public`: `/health`, `/players/{player_id}/balances`, `/entries/{journal_entry_id}` (`x-api-key`) |
| 9181 | HTTP `admin`: every posting, one endpoint per operation (`x-api-key`) |

In the cloud: `infra/digitalocean/` (DigitalOcean Kubernetes; its README is the design and the
steps).

Containers: `ledger-service-service`, `ledger-service-postgres-ledger`,
`ledger-service-rabbitmq-payments` (publish with `rabbitmqadmin` inside it, as `story.sh` does).

## Rules

- **The ledger changes spec first** (`docs/5-changing-the-ledger.md`). `docs/` is the specification
  people review: a change to an operation, an account type, a flow or a reason updates its page in
  the same change, words first, then the YAML, the code and the tests. A changed or new operation
  gets a step in `docs/examples/story.py`; regenerate the examples (`docs/examples/up.sh`, then
  `docs/examples/render.py`) from the image built from the change, and commit the pages with it.
- **Everything on the wire is a number or an enum** (`protocol/spec/enums`): currencies are ISO 4217
  numeric codes, reasons and providers the platform's enums. Strings only for ids and free text.
- **The YAML enums are the definition, the ledger uses the generated ones.** Account types,
  operations, owner/ref/link types, money types, currencies, reasons and posting results are
  `protocol/spec/enums/*.yaml` (a storage fault is boxpp's `StorageErrorType`); the ledger library includes the generated headers and
  never defines its own enum or numeric constant for them. A new account type or operation is a YAML
  value first, then the chart's description of it (`src/logic/operations/chart/StandardCatalog.cpp`).
- **Nothing in the ledger throws.** Operations that can refuse return `Result<JournalEntrySpec>`,
  postings a `PostingOutcome`, reads and the storage a `boxpp::StorageResult` (boxpp's, with its `StorageErrorType`); sqlpp11's
  exceptions are caught at one boundary, boxpp's `boxpp::guardedPostgres` (every query of
  `storage/` runs inside it) and,
  in the tests, where they connect. Every ledger function is `noexcept`, and nothing is undefined
  behaviour: checked access (`<boxpp/CheckedAccess.hpp>`), overflow-checked sums. The repository's C++
  rules (`../../.claude/rules/cpp-code.md`: fixed-width integers, `const` one-statement
  initialisation, "No throw", "No crash") apply here too.
- **Money is integer minor units.** Never a float, never a negative transfer amount (the direction
  is from → to).
- **A money type never goes without its currency, nor an amount without both.** In the spec every
  amount is a `Funds` (`money_type`, `currency`, `amount` in `PositiveCents`; `FundsOrZero` with
  `CentsOrZero`, `SignedFunds` with any `Cents`, `FundsChange` with `NonZeroCents`: signed, never 0),
  and a kind of money without an amount is a `MoneyConfig` (`money_type`, `currency`). No request,
  event or answer carries a bare `Currency`, `MoneyType` or amount field. A request with several
  amounts carries each as its own `Funds`; its operation refuses (Invalid) amounts in different
  money configs. The ledger's kind of money is the same `MoneyConfig`; there is no other type for it.
- **One name per event.** An operation (`LedgerOperation`) is area + subject + verb in the past
  (`CasinoBonusActivated`); its request carries the same name; its endpoint is the same words in
  the present as a path (`/casino/bonus/activate`); its ledger function is the words after the area
  in the area's namespace (`casino::bonusActivated`). A ledger-owned reason (97 and up) uses the
  operation's name. An account owned by the house starts with `House`, a player's money account
  with `Player`. Numbers never change; a retired number is a comment and is never reused.
- **A request says what kind of operation it is.** It derives from its base model and adds only
  its own fields: `PlayerOperation` (player_id + idempotency key), `PlayerOperationWithReason`,
  `TournamentSeat`, `CasinoRound`, `CasinoBonus`, `PaymentHold` (in `models/requests/`) and
  `Payment` (also the root of the RabbitMQ payment events, which are the HTTP requests too). A value used in several places is a type, never repeated
  constraints: `ExternalRefId`, `IdempotencyKey`, `Actor`, `Comment`, `PlayerId`, `JournalEntryId`.
- **Narrow everywhere, at the source.** Every model field has the strictest type that fits its
  meaning (a type from `spec/types`, an enum, a `const:`), never a bare `u64` or `string`: the
  stricter the types, the fewer the bugs and the shorter the code. A constraint goes on the model
  every layer derives from (`Account` takes `OwnerId` and `AccountRef`), so requests, responses and
  storage rows all inherit it; a layer never narrows late what its parent could have said.
- **Amount types carry meaning, not invented limits**: `Cents` is any `i64`, `PositiveCents` is at
  least 1, `CentsOrZero` at least 0, `NonZeroCents` `except: [0]`. Operations that add, negate or
  scale request amounts use `logic/core/CheckedArithmetic.hpp` and refuse an overflow as Invalid.
- **Every amount the ledger computes is a `Cents`**: balances, sums, what a planner moves. Arithmetic
  on strong numbers gives the plain `int64` (boxpp's rule), and `asCents(...)`
  (`logic/core/AsCents.hpp`) types the result again; it also widens a `PositiveCents`,
  `CentsOrZero` or `NonZeroCents`. No alias for a raw amount; a plain `std::int64_t` only for what
  isn't money (participation weights, the rake-points ratio) and at the database boundary.
- **One posting, one transaction.** A handler posts one entry; the engine runs it in one database
  transaction (accounts locked, idempotency and the operation's checks under the locks). Anything a
  posting depends on is checked inside that transaction, never read before it: an entry that acts
  on other entries (a rollback's targets) declares them in `acts_on`, and the engine refuses, under
  the locks, a target that was reversed or already acted on.
- **Everything the ledger passes is a generated model or strong type** (`logic/core/ProtocolTypes.hpp` names
  them). An operation's journal entry is a pure static member of LedgerService that takes only its
  validated request (`LedgerService::planDepositApproved(const DepositApproved&)`, in `src/service/DepositApproved.cpp`): the reason, actor and comment come from the request (the operation's own
  reason where it has none), the posting service from the engine's `LedgerOptions`. The engine
  answers a `PostingOutcome` (a `Receipt`, plus the transfers it posted and the accounts it closed)
  and its reads return `…Data` models by value. A model is built from its fields
  (`XValidator::create({.field = …})`, `M::Fields`), a changed one from `m.fields()`, and the only way
  to an ancestor is `XValidator::toAncestor(m)`: a Receipt is `PostingOutcomeValidator::toReceipt`,
  a balance `AccountDataValidator::toAccountBalance`, never field-by-field copies. No hand-written
  data struct a model could be; what a model can't hold (a planner, a callback) rides in a thin
  class deriving from it (`JournalEntrySpec`, `Reconciliation`). A model built only from valid parts
  is `expectValid(...)` (its refusal is a bug, `boxpp::fatal`); one from input is `asResult(...)`, a
  `Result`.
- **A builder of validated parts never returns a Result.** An account from a `PlayerId`, a
  `MoneyConfig` and a `ExternalRefId`, a transfer of a `PositiveCents` between two accounts, a link from a
  `ExternalRefId` or a uuid: their models can't refuse them, so the builder returns the model (`Account`,
  `TransferLine`, `JournalEntryLink`) and uses `expectValid(...)` inside. Only what really can fail
  returns a `Result`: a transfer of a computed `Cents` (refused at 0 or less; `transferIfAny` in a
  planner, none for 0), a value composed from several parts that could exceed its type (type the
  parts so it can't, where possible), and the journal entry (`getJournalEntrySpec(...)`). The builders are
  `logic/operations/Accounts.hpp`, `Links.hpp`, `Transfers.hpp`, `MoneyConfigs.hpp` and
  `JournalEntries.hpp`.
- **Check what can fail step by step, returning the first failure at once.** Build a `Result`, check
  it, return its error when it failed, then go on; never build several and collect them afterwards
  (no `firstError`, no `all(...)` over results, no `Result<Account>` passed on to the next builder).
- **Never `.value()` a strong type to call our own code: our functions take strong types.** A
  builder takes the `PositiveCents`, `ExternalRefId`, `PlayerId` or uuid itself (`transfer(fromAccount,
  toAccount, request.funds().amount())`); `.value()` is for text and arithmetic only (an
  idempotency key, a sum).
- **Names say what a value is.** A `MoneyConfig` is `moneyConfig` (`getMoneyConfig(funds)`,
  `getAllowanceMoneyConfig`, `getRakePointsMoneyConfig`), never "money" or "unit". A variable or parameter
  holding an `Account` ends in `Account` (`fromAccount`, `debtAccount`). Account builders are named
  after their `AccountType` plus `Account` (`getPlayerAvailableAccount(playerId, moneyConfig)`,
  `getPspClearingAccount(provider, moneyConfig, transactionId)`), one per type, all in
  `logic/operations/Accounts.hpp`, and operations name accounts only through them; a sharded
  account's builder takes what its shard comes from (the transaction, the round, the hand) and
  picks the shard itself: no caller computes or passes a shard, and no helper wraps a builder; links likewise
  (`getGameSessionLink(tableId)`, `getPaymentTransactionLink(transactionId)`) in `logic/operations/Links.hpp`.
- **The storage is the ledger's one door to its data** (`../../.claude/rules/service-runtime.md`,
  "Storage"): `storage/engine/Storage.hpp` (`StorageReader` + `begin()`) and `StorageTx.hpp`, implemented
  by `storage/PostgresStorage` (and, for the differential tests only, `tests/support/MemoryStorage`). Every read or write, the startup catalog
  check included, is a member of both; nothing outside `storage/` touches SQL or a connection.
- **The storage hands out validated models, never raw values.** `storage/engine/Storage.hpp` returns
  the protocol's storage models (`protocol/spec/models/storage/`, every one named `…Data`:
  `AccountData`, `JournalEntryData`, `TransferData`, `PostingData`, …) and takes them for what it
  writes. There is no hand-written row struct and nothing converts between the engine and a
  storage: the PostgreSQL storage reads a row into its model with boxpp's row reader, the in-memory
  storage keeps the models themselves. A stored row that breaks its model is a `Corrupt` storage
  failure (boxpp's `<boxpp/service/storage/postgres/PostgresRows.hpp>`, `modelFrom()` / `corrupt()`). The storage is hand-written (no storage spec).
- **One name per concept, database and protocol alike.** A column has its model field's name, so a
  row reads into its model with no mapping. A column or field that references another row or a
  catalog row is `<what>_id`, named from its own table's point of view: `ledger_account.type_id`
  (not `account_type_id`), `operation_id`, `reason_id`, `status_id`, `money_type_id`, `currency_id`,
  `journal_entry_id`. Every enum the journal stores has a catalog table seeded from its YAML
  (`ledger_seed_sql`), and its column is a foreign key to it: no value list in SQL. The journal's
  own tables (entry, link, transfer, posting) have no foreign keys to each other or to accounts:
  the engine writes them from ids it has just locked, and the reconciler checks them (HANDOVER). A
  journal entry is always "journal entry" (`JournalEntryId`, `journal_entry_id`, `JournalEntryHeader`), never
  a bare "entry", which also names a poker `waitlist_entry_id`. References in requests, events and
  answers follow the same rule: `player_id`, `table_id`, `aggregator_tx_id`, `transaction_id`.
- **Postings go through operations** (`src/logic/operations/`), never ad-hoc `JournalEntrySpec`s in a
  handler, and never SQL against the journal tables: they are append-only, and the reconciler
  reports anything that writes around the engine.
- **Every posting has an idempotency key**, from the caller or the operation (payments: transaction
  + state).
- **One migration until production**: `db/ledger/migrations` holds one file, the whole schema
  (collapsed 2026-12-14; nothing is in production). After the first production deployment, **a
  schema change is a new migration**, then `tools/boxpp db snapshot examples/ledger_service`;
  commit `schema.sql` with it. The storage's table classes come from that snapshot. In the cluster
  the previous release runs on the new schema during a rollout, so a migration expands first and
  contracts a release later (`infra/digitalocean/README.md`).
- **The catalog rows are generated** into the migration, between its markers, from the chart and
  the YAML enums (`ledger_seed_sql <migration>`); `ledger_tests` fails when they differ
  (`CoreTest.cpp`, `Chart.MigrationCatalogRowsMatchTheChartAndEnums`).
- Every posting endpoint takes a list (`array<Model>`) and answers 207 Multi-Status with a list of
  Receipts, each its item's status (refusals and `Unavailable` included; never a 5xx for one item):
  the handler is `return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::<operation>));`
  (boxpp's `EachOf.hpp`; an empty item answers `emptyItemAnswer()`, a Receipt refused as Invalid)
  over the operation's method, which is one line,
  `return getReceiptOfPosting(ledger::operations::<area>::<fn>(request));`, so every outcome becomes
  the same Receipt (`refusedReceipt()` for what the service refuses itself, a rollback's missing
  target). Every other handler is `return Result::of(service.<method>(…));` (reads:
  `boxpp::ServiceResult<Model>`, NotFound → 404, Unavailable → 503; RabbitMQ: `ServiceResult<EntryPosted>`,
  Unavailable requeued, a refusal nacked; the chron job `ServiceResult<void>`). Handlers hold no logic;
  nothing a handler reaches is global: the engine, its storages and the reconciliation checkpoint
  are `LedgerService`'s members.
