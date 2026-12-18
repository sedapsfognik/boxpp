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

1. `protocol/spec/service/LedgerService.yaml` — `http/admin/post/p2p/transfer`: the contract.
2. `protocol/spec/models/requests/P2pTransferred.yaml` — what a valid request is (a `Funds` amount is a
   `PositiveCents`, `IdempotencyKey` 1–128 characters). boxpp rejects anything else with 400 before any
   code of ours runs.
3. `src/HttpAdminPostP2pTransfer.cpp` — the whole handler: one operation call.
4. `src/logic/operations/other/P2pTransferred.cpp` (`p2p::transferred`) — the posting rule:
   which accounts, which amounts.
5. `src/storage/engine/Ledger.cpp` (`post`, `postCore`) and `engine/detail/PostingRun.cpp`
   (`run()`, one step per stage) — locks, idempotency, planner, postings, the `seq` guard.
6. `src/storage/PostgresStorage.cpp` and `storage/detail/` (`PostgresTx.cpp`,
   `PostgresQueries.cpp`) — the SQL, as typed sqlpp11 over tables generated from
   `db/ledger/schema.sql`.

## What each part brings

**boxpp** (the framework) — the service is one handler file per endpoint and one class, `LedgerService` (`src/service/LedgerService.hpp`), that holds the engine and answers every operation:

- One YAML spec is the contract. Models, validation, routing, API-key auth, JSON, the C++ and
  TypeScript clients and the service skeleton are generated from it; the handler body holds
  business logic only.
- Resources by name (`http: [public, admin]`, `postgres: [ledger]`, `rabbitmq: [payments]`): the
  service refuses to start if the settings and the spec disagree.
- The same posting over HTTP and RabbitMQ (`DepositApproved` is the event twin of
  `POST /deposit/approve`, the same model), and a scheduled job, each with its own handler macro.
- Database: dbmate migrations → a committed `schema.sql` snapshot (`tools/boxpp db snapshot`,
  checked by `tools/boxpp db check`) → sqlpp11 table classes generated at build time. A query
  that names a column the schema lacks doesn't compile.
- Local environment from the spec (Terraform), Docker-gated tests.

**ledger** (the library) — the money rules:

- Double entry: every entry is balanced transfers; balances are derived; journal tables are
  append-only (a database trigger enforces it).
- Idempotency on every posting (same key + same request = `already_posted`, different request =
  conflict), reversals at most once, accounts locked in id order with a `seq` guard.
- The chart of accounts and the operations of payments, poker, casino, tournaments and promotions;
  this service exposes every one of them, one endpoint per operation.
- Reconciliation of invariants I1–I11, incremental from checkpoints (I11: linked balances, e.g. rake points = rake × 10⁶).
- Tests: unit, per operation, property-based, a differential test (PostgreSQL storage vs the
  in-memory oracle on random operation sequences) and concurrency tests (deadlocks, idempotency
  races, concurrent account creation).

## Decisions taken here (review them)

| Decision | Why | Alternative |
| --- | --- | --- |
| **The ledger runs on PostgreSQL**, its storage rewritten on boxpp's sqlpp11 stack | boxpp's way (generated tables, pooled connections); the MySQL C API storage was a separate stack | Keep MySQL (boxpp has a MySQL client too) |
| **The ledger is its own service with its own database** | One owner per database (boxpp's rule) | Embedded in account_service, sharing its MySQL — see the first open question |
| A refused payment event is **nacked, not requeued**; an `Unavailable` one (database down or busy) **is requeued** | A refused posting won't succeed on retry and needs a person; a database blip will, and postings are idempotent | A dead-letter queue (not wired yet) |
| **Validation is the model's**: e.g. an adjustment is a `FundsChange` whose amount is `NonZeroCents` (`except: [0]`): signed, and 0 is refused by the model, never checked in code | boxpp validates the body before the handler runs | Checks in handlers |
| The service **refuses to start** if the database's catalog differs from the C++ chart | A posting would use ids the database disagrees on | Warn and continue |
| **Everything on the wire is a number or an enum**; strings only for ids and free text | Generated clients catch a wrong value at compile time | Strings (`"EUR"`, `"posted"`) |
| `Currency` numbers are **ISO 4217 numeric codes** (EUR 978) | The standard code, and what the ledger stores: no mapping | The platform's own ids (GBP 1, EUR 2, USD 3), which `protocol/spec/enums/Currency.yaml` in the platform uses; USDT has no ISO code |
| `UpdateBalanceReason` and `PspId` (account_service's `PaymentProvider`) are the platform's full enums, same names and numbers, copied from account_service's C++ headers | Any platform reason can be posted and read back | The platform should own them as YAML specs both sides generate from |
| Fixed reasons per endpoint (deposit `DepositApproveByPp`, P2P `TransferMoneyP2P`, …); the caller gives it for returns, adjustments and reversals | Those are the only ones that vary | A reason on every request |
| **The spec's YAML enums are the only definition** (account types, operations, owner/ref/link types, money types, currencies, reasons, posting results, storage faults); the ledger library uses the generated enums | One source of truth, no synchronisation step; a new value starts in YAML | Generating the YAML from the C++ chart (the first version) |
| **`OwnerType`, `AccountRefType`, `LinkType`**, like `AccountType` (tables `ledger_owner_type`, `ledger_account_ref_type`, `ledger_link_type`; columns `*_type_id`) | One word for every classifier of the chart: there was no difference between a "kind" and a "type" | `OwnerKind`, `RefKind`, `LinkKind` next to `AccountType` |
| **The ledger never throws**: operations return `Result`, postings `PostingOutcome`, reads and the storage `StorageResult`; sqlpp11's exceptions are caught in the PostgreSQL storage only | boxpp's error model, everywhere | Exceptions inside the library (the first version) |
| API keys on both servers | boxpp's simplest auth, enough locally | JWT (boxpp supports it per endpoint) |
| **Every balance operation account_service performs has an endpoint** ([COMPATIBILITY.md](COMPATIBILITY.md)), limits staying with the callers | account_service's custom updates move to the ledger through the generated client | Limits in the ledger |
| **Hand results are posted as today's per-player nets** (`PokerHandNetsSettled`): rake from whoever paid it, losers' chips to winners in the order given | The game server sends nets, not pots | Pairwise settlement from pots (`PokerHandSettled`, kept), which needs a game-server change |
| **Target for hands: the game server sends each player-to-player transfer and each player's rake** (`PokerHandSettled`, 23); the ledger checks they balance and books them, it doesn't compute them from pots. `PokerHandNetsSettled` (27) is retired then. Until the game server sends them, nothing changes — decided | The money's real path from player to player is on record (chip dumping, disputes), and the game logic stays in the game server | `PokerHandSettled` computing the transfers from pots (what it does today) |
| **Tournaments get a real pool and chips**: buy-in → `tournament_pool`, fee → `house_fee_income`, chips from `tournament_chip_issuer` | Today real money vanishes at buy-in and prizes appear from nowhere | No pool (chips only) |
| **Chips move only with money** — decided: `TournamentChips` (35) is retired; a rebuy or add-on is `TournamentBoughtIn` again (`reason` Rebuy or AutoRebuy), leaving the table is `TournamentCashedOut` (37). `TournamentRegister` (30) and `TournamentOverlay` (32) are retired: `TournamentBoughtIn` issues the chips, `TournamentPrizeAwarded` covers what the pool lacks | Chips without money let a paid rebuy issue chips the pool never got, with any reason | A chip adjustment endpoint (with or without an actor) |
| **The casino bonus is wallet v2** (`fix/welcome-pack-withdrawal-v2`): the ledger holds the principal (`player_bonus_deposit`), held winnings and the allowance; bonus money stays in the casino. The first design (bonus money and wagering in the ledger: operations 40 and 43, `player_bonus_locked`, `bonus_wager_*`, the `Wager` money type) is retired | What casino_service `develop` calls | Keep the first design in the library, unexposed |
| **A rollback of spent money becomes debt** (`player_debt`), not a negative available | Available is never negative in the ledger | Refuse the rollback |
| **2026-12-14. Batches answer 207 Multi-Status**: every posting endpoint answers its list of Receipts as 207, each Receipt its item's status (posted, refused, or `Unavailable` when the database failed it) | The answer says what it is: several statuses in one body, not a forced 200 | 200 with the list; 503 for the whole batch when the database is down |
| **`NothingToPost`** is a receipt of its own (in the 207 list): a lost round, a late settle with no allowance left, an empty flush | Today they are accepted; nothing moves | 4xx |
| **D-R1. New reasons** `CasinoDepositReserved` 97, `CasinoDepositReleased` 98, `CasinoBonusActivated` 99, `TournamentClosed` 100, `CurrencyConverted` 101 (and welcome v2's `CasinoBonusForfeiture` 96), named like their operations — decided | Money the ledger books where account_service writes no audit row today. The platform takes the same numbers: game_engine `UpdateBalanceReason`, account_service `V1.362__ledger_update_balance_reasons.sql` | Reuse existing reasons |
| **D-R7. New reasons** `DepositHeld` 102, `DepositReleased` 103, `FundsConfiscated` 104, `DepositChargedBack` 105, `DebtWrittenOff` 106, for the six new endpoints (`/deposit/hold`, `/deposit/release`, `/deposit/refund` with #80–82, `/deposit/charge_back`, `/funds/confiscate`, `/debt/write_off`) — decided | account_service has no reason for holds, chargebacks, confiscations or write-offs. The platform takes the same numbers and names, as for D-R1 | Reuse #80–82 or ManualBalanceEdit |
| **D-R2. Employee and volunteer prizes (#72, #73) are payroll** (`house_payroll_expense`) — decided | A payment to staff is a cost of staff, like #60, #70, #71 | Bonus expense (decision record §4.6) |
| **D-R3. A PRM or risk-manager decline (#8, #91) keeps the money as `player_withheld`**, shown apart — decided | Still the player's money, not playable or withdrawable. Player-facing totals leave it out; admin views show it as its own line (`GET /players/{p}/balances` returns it as its own account type) | Book it to the house, as today's rows effectively do |
| **D-R4. The withdrawal revision is the ledger's**: `GET /players/{p}/withdrawal_revision` = the entry of the player's latest withdrawal request — decided | Casino and account api both read the ledger; the casino stops storing welcome v2's `bonus/context.withdrawal_revision` | Drop it; or carry it in the settle request |
| **D-R5. Participation rake is exact, in rake points** — decided | The hand books its rake in whole cents (as the pots were raked) and each player's participation rake, a double today, in RAKE_POINTS (a money type): 10⁶ points per cent, the money type's `RakePoints*` (1003 for real money), split by largest remainder so a hand's points are exactly rake × 10⁶. Rakeback, deposit and referral bonuses read the points and round once, when they pay. Invariant I11 keeps points issued = `house_rake` × 10⁶ | Round per hand (loses fractions); doubles (sums depend on order, can't reconcile); NUMERIC everywhere |
| **D-R6. Wins after a cancelled bonus are forfeited**; a rollback takes them back from the forfeit; a rollback of a win settled with a completed bonus is refused (422) for manual review — decided | Matches welcome v2, which reports a reconciliation error there | Take it back as debt and reopen the allowance |
| **Every amount is `Funds`** (money type + currency + cents; `FundsOrZero`, `SignedFunds`, `FundsChange`), a kind of money without one a `MoneyConfig`. `Cents` is any value (balances, results); requests use `PositiveCents` (≥ 1), `CentsOrZero` (≥ 0) and `NonZeroCents` (signed, `except: [0]`, instead of a `Direction` field) | A money type never travels without its currency, nor an amount without both (as account api's Funds); several amounts in one request are each a `Funds`, refused (400) in different money configs | Currency + optional money type + bare amounts |
| `Currency` keeps ISO 4217 numbers; the platform's non-ISO currencies get the ledger's own codes from 2001 (TournamentChip, PlayMoneyChip, CastaCoin, USDT) | ISO where it exists; every money config has a currency now | The platform's own numbering (GBP 1, EUR 2, …) |
| `MoneyType`: the platform's 1-5, the ledger's own money types from 1000 (Allowance, BonusSlot, RakePoints*; 1000 Wager is retired) | Clear of future platform types; no arithmetic on enum values | Gaps (1100 + raked type) |
| **One live casino bonus per player and currency** (the slot is booked in the bonus's currency) | A money config always has a currency | Across currencies (needed a money config without a currency) |
| **A rollback acts on its targets' entries** (`acts_on`): refused under the locks when a target was reversed or already rolled back, and a rolled-back entry can't be reversed | Two rollback callbacks of one bet, or a rollback and a reversal, returned the stake twice | Reading the targets before the posting's transaction |
| `.clang-format` (team style + one member per line, braces everywhere, BOXPP macros declared) and `tools/boxpp-format`; the pre-push hook checks it | Formatting by tool, not by hand; no `clang-format off/on` | No committed style |
| **One name per event** — decided: an operation is area + subject + verb in the past (`CasinoBonusActivated`); its request carries the same name; its endpoint is the same words in the present as a path (`/casino/bonus/activate`); its ledger function is the words after the area, in the area's namespace (`casino::bonusActivated`). House accounts start with `House`, player money accounts with `Player`. Numbers stay; a retired number is never reused | One name runs from the request to the stored entry, so a reader never maps between vocabularies | Names per layer (REST nouns, command requests, mixed operation names: what the service had) |
| **VolunteerSalary (60)** is spelled right in the ledger's enum | Numbers go on the wire, so the name is the ledger's own | The platform's VolounteerSalary; the platform keeps it, since it stores the name in its database and maps it in its API |
| **Every posting endpoint takes a batch** — decided: the body is a JSON list of the operation (no wrapper object), the answer a list of Receipts in the same order. Items are independent: each is its own entry and transaction with its own idempotency key, and its Receipt carries its result and error. Per-event arrays inside operations (players[] in cash-outs, prizes[], recipients[]) are not added: a batch of single-player items covers them | gs and account_service batch today; one shape for every operation; a resent batch returns the same entries item by item | An all-or-nothing batch; arrays inside chosen operations; a `/batch` path beside each endpoint |
| The seed migration (`…_standard_chart.sql`) was **regenerated in place** for the new chart | Nothing is deployed yet; a local database must be recreated (`terraform destroy` + `apply`) | A new migration per chart change — required from the first deployment on |
| **2026-12-14. `psp_clearing`** (it was `provider_clearing`): account type 70 is the payment service provider's clearing account, named like `house_psp_fee_expense`; a migration renames the code, the number stays — decided | Says whose clearing it is, next to `casino_aggregator_clearing` | `payment_provider_clearing`; keep `provider_clearing` |
| **2026-12-14. Payment extras are request fields** — decided: `house_absorbed_fee` (`DepositApproved`), `tax` + `tax_country` (`WithdrawalPaid`), `state_row_id` (every payment) are optional fields of the requests, over HTTP and RabbitMQ; `DepositExtras` / `WithdrawalExtras` are gone, and with them the key's state override: a payment's key is always `{transaction}:{operation}` | Everything the library books is reachable through the API, and the HTTP and RabbitMQ twins can't key the same payment differently | Remove the features; keep them library-only |
| **2026-12-11. No throw, no crash** (boxpp's policy, `.claude/rules/cpp-code.md`): every ledger function is `noexcept`, the storage port's virtuals too (an implementation, a test double included, must be `noexcept`); no `[]`, `.at()`, `front()`/`back()` or `substr` (`<boxpp/CheckedAccess.hpp>`; `ledger_core` adds boxpp's header path, it links nothing of boxpp). What threw or was undefined is now a value: a posting on an account the spec didn't declare is `Invalid` (it was `std::out_of_range`), rows `lockAccounts` didn't return `Unavailable`, an INSERT … RETURNING without a row a `Failed` storage result, a rollback whose legs overflow `PreconditionFailed`; `getLegs` with no `keyOf` gives no legs; `splitRakePoints` and the pot split give zeros for inputs their callers refuse (negative weights, a rake too large to count in points); the reconciler reports a running balance that overflows as I2 and sums entries in 128 bits. The service: a stored value the API can't show is logged and answered 503 (it threw, 500: a spec can't declare 500); a Receipt its model refuses is `boxpp::fatal` (it has no constraint a posting can break); a pool that isn't connected lends a Lease without a connection (`Failed`). `requestHash` hashes byte by byte, the same bytes as before on little-endian machines, so stored hashes still match | A missed case is a value or a crash in tests, never undefined behaviour in production | Exceptions caught in the service (what boxpp's handler guard did) |
| **2026-12-14. The casino aggregator's clearing account is sharded**: 64 accounts per aggregator and money config, ref `<aggregator_id>:<shard>`, the shard from the round id (`getShard`, as a poker hand's rake), so a round's bet, win and rollback meet on one account; the aggregator's balance is the sum of its shards. `aggregator_id` is an `AggregatorId` (an `ExternalRefId` of at most 61 characters) so the ref fits. The three operations stay version 1: the account's ref says which rule booked an entry. Accounts from before keep their balance and count in the sum; a rollback of a round booked there goes to the round's shard | Every bet locked one row per aggregator and currency: measured on PostgreSQL with 8 cores, about 900 bets a second whatever the load (`tests/LoadTest.cpp`); with 64 shards about 6700, the database's CPU the limit | One account per aggregator (today's ceiling); a shard per player (a round's win could land elsewhere than its bet); house accounts booked without a lock (a deeper engine change); version 2 of the three operations |
| **2026-12-14. Shard counts are rules of the chart** (`chart::getShardCount`: house_rake and house_rake_points_issuer 16, casino_aggregator_clearing 64, every other type 1), not service settings and not request fields: `HandSettlement` loses `rake_shards` (PokerHandSettled has no endpoint yet, so no caller sent it). Not stored in the database: nothing there reads it | A count decides which account a request books to and is part of its request hash: changed at runtime, a retry would be refused as a conflict, a round would split over shards, instances could disagree | A service setting; a request field (what rake_shards was); a column of ledger_account_type (a migration for a value no query reads) |
| **2026-12-14. The PSP clearing account is sharded** like the casino aggregator's: 64 accounts per provider and money config, ref `<provider>:<shard>`, the shard from the payment's transaction uuid (`getShard`), so a transaction's deposit, chargeback, refund or payout meet on one account; the provider's balance is the sum of its shards. The five operations stay version 1 (the ref says which rule booked an entry); accounts booked before keep their balance and count in the sum | On managed PostgreSQL a posting holds its locks for a dozen network round trips: deposits over 20 providers peaked at ~170/s with one row per provider, the database at 10% CPU, more connections or pods changing nothing | Shard by player (a provider's deposits for one player would still meet, but a chargeback could miss its deposit's shard); keep one row and shorten the transaction only |
| **2026-12-14. House accounts a player posts to are sharded by the player**: 64 per money config for `house_fee_income`, `bonus_control_source`, `house_confiscation`, `house_bonus_forfeit`, the expense accounts (`house_psp_fee_expense` by transaction, as its clearing account; `house_overlay_expense` and a pool's rest by tournament), `tax_payable` (`<country>:<shard>`), `house_fx_position`, `house_manual_adjustment`, `house_opening_balance` (by the opened account's owner). Twelve no-ref types take the Shard ref type; a migration gives their existing account ref `0`. The builders take the key and pick the shard | On staging, with the clearing accounts sharded, every remaining single-row house account was the limit: ~190 req/s for the full operation mix, the database mostly waiting on row locks | Shard by idempotency key (a reversal could land on another shard and push a never-negative one below 0); keep them single and only shorten the transactions |
| **2026-12-14. A posting writes in one statement** (`StorageTx::writeJournalEntry`, `JournalEntryWriteData`): the journal entry (`ON CONFLICT DO NOTHING`, no savepoint), its links, transfers (ids from their sequence), postings and every account's balance, seq and close, guarded by the locked seq, are one PostgreSQL statement with parameters (libpq `PQexecParams`). A Duplicate when the key or reversal exists, a ConcurrencyViolation when a guard fails | On a managed database every statement under the locks is a network round trip; the database's sessions sat idle in transaction waiting for the next one. One write instead of 4 + transfers | Keep one call per table (sqlpp11 typed queries) |
| **2026-12-14. A posting waits at most 500 ms for a lock, then answers Unavailable** (`BEGIN; SET LOCAL lock_timeout`): a lock timeout is no longer retried | A request over a second is critically bad (the owner's budget); retrying a lock timeout ten times queued a busy account's postings for seconds | Retry with back-off; role-level lock_timeout (PgBouncer keeps server sessions an hour) |
| **2026-12-14. Postings keyed by (account_id, seq); the reversal index partial; no created_at index**: `ledger_posting`'s primary key on `id` was never scanned next to the unique (account_id, seq), so that is the primary key now (one index insert less per posting row); `reverses_journal_entry_id`'s unique index skips the NULL of nearly every entry; nothing read `idx_ledger_journal_entry_created` | Index inserts are most of a write | Keep them |
| **2026-12-15. Measured: the database plan sets the capacity** (`6f2946a`, catalog foreign keys kept, k6 every posting endpoint, 2-minute plateau). 2 vCPU (db-s-2vcpu-4gb): rate 100 on a fresh database 640 req/s, median 31 ms, p99 479 ms, every endpoint under 1 s; rate 130 722 req/s, p99 2.7 s. 4 vCPU (db-s-4vcpu-8gb, the replica grown with it): rate 130 823 req/s, p99 658 ms; rate 160 1,005 req/s, median 15 ms, p99 660 ms (only `/casino/roll_back` over, 1.03 s); rate 200 1,172 req/s, p99 1.6 s; rate 150 on a fresh database 945 req/s, median 9 ms, p99 460 ms, every endpoint under 1 s (worst 888 ms). The write statement went from 3.4 ms to 1.2 ms on the larger plan; at 1,000 req/s the API pods sat at their 500m request and the HPA ran 3–4 of them. `/casino/roll_back` is the slowest operation on every run (it reads what acted on its target). Back on 2 vCPU (`6bba100`, fresh database, rate 100): 630 req/s, p99 612 ms, `/casino/roll_back` 1.02 s, so on 2 vCPU that operation sits at the line. Staging's primary went back to 2 vCPU afterwards, but DigitalOcean had grown both disks to 140 GiB and never shrinks one, so the replica couldn't come back from 4 vCPU (its smaller plans cap a replica's disk at 60 and 120 GiB). The owner had both recreated the same day: db-s-2vcpu-4gb with 60 GiB, replica db-s-1vcpu-2gb with 60 GiB, the schema migrated again. On it, rate 100: 633 req/s, median 11 ms, p99 192 ms, worst endpoint 400 ms, the best 2-vCPU run (it has no `pg_stat_statements`, which the measurements had added, and is a fresh host; the two weren't separated) | A 4-vCPU plan is the way to ~1,000 req/s under 1 s; the owner decides whether to keep paying for it | — |
| **2026-12-15. The ledger's tunables are settings** (`LedgerSettings`, the settings JSON's `service` section; boxpp's new `settings: <Model>` key): `db_lock_timeout` 500 ms, `max_retries` 10, `reconcile_overlap` 10,000, `reconcile_batch` 1,000. They were constants in `PostgresTx`, `LedgerLifetime`, `ChronReconcile` and `DefaultReconcileOptions` (now the tests' `testReconcileOptions`). One copy of the values: `config/settings.example.json`, which both Terraform stacks read | The owner: as few constants as possible | Optional fields with defaults in code (still constants) |
| **2026-12-15. A keyed posting's idempotency lookup rides with the account locks** (`StorageTx::lockAccountsAndFindPosted`; on PostgreSQL the lock statement and the key's `SELECT … FOR UPDATE` in one pipelined round trip, run in that order, so the key is still read under the locks). A posting is now three round trips at most: BEGIN + locks + key, the reversal/acted-on reads when it has them, the write + COMMIT. The lookup after a duplicate insert (a concurrent twin) still reads afresh | One round trip less per posting, while the accounts are locked | — |
| **2026-12-15. No foreign keys between the journal's tables** (owner, 2026-12-15) (posting → account, journal entry, transfer; transfer → account ×2, journal entry; link → journal entry; journal entry → reversed entry). Every posting checks ~19 of them, each an index probe and a key-share lock. Without them (staging tonight, with the catalog ones also off), rate 100 went from 616 req/s, median 535 ms, p99 1.4 s to 642 req/s, median 29 ms, p99 312 ms, and the database's time per run halved. Dropped from the migration: the engine writes every row in one statement from ids it just locked or inserted, and the reconciler checks the journal, so they were defence in depth at about half the database's capacity. Clean A/B on a wiped database, rate 100: with them 602 req/s, p99 2.1 s; without them (and without the catalog ones) 634 req/s, p99 603 ms. The catalog columns and the reconciliation checkpoint keep theirs | The biggest cost left | Keep them |
| **2026-12-14. The account key is owner first** (`uq_ledger_account (owner_id, type_id, money_type_id, currency_id, ref)`, no separate owner index): with type first, the lock statement's join was planned on the (owner_id, type_id) index and filtered thousands of the house's owner-0 rows per account (24 ms for two accounts, 743 pages a call); through the owner-first key it is 0.5 ms. At rate 100: 608 req/s, p99 2.0 s (was 490, p99 3.6–4.2 s) | The single biggest cost a posting had | Keep type first and add a hint |
| **2026-12-14. No index per transfer side, none on posting.transfer_id**: `getTransfers` reads an account's transfers through its postings (`(account_id, seq)`), so `idx_ledger_transfer_from`, `idx_ledger_transfer_to` and `idx_ledger_posting_transfer` (never scanned under load) are gone: three index inserts less per posting | Unread indexes cost every write | Keep them for ad-hoc queries |
| **2026-12-14. 4 database connections per pod** (`instance_pool_size`): with cheap statements the 2-vCPU database serves the most with few connections; 8 per pod lost throughput to contention, 14 more so | Measured | One connection per HTTP thread |
| **2026-12-14. Connections are recycled** (boxpp's HTTP `keep_alive_requests`, 1000 in Kubernetes): a kept-alive client stayed on the pod it first reached, so pods the HPA added got none of the load (one pod at 163m CPU, two at 20m, and the busy one's 4 connections queued every request: median 520–710 ms at rate 100). After about 1000 requests a connection is answered `Connection: close` and the client reconnects through the Service | Scaling out only helps if new pods get traffic | A service mesh or per-request balancing |
| **2026-12-14. PostgreSQL 18 on DigitalOcean** (`database_version`, in place from 16): a posting locks 36 relations (5 tables, their indexes, the catalogs its foreign keys reference); 16 keeps 16 per connection in its fast path and sends the rest through the shared lock manager, whose LWLocks (`LockManager` waits) grew with concurrency. 18 keeps 64. Measured at rate 100 the waits went away but throughput didn't move (431 req/s against 477 on 16): it was a cost, not the limit. Since 2026-12-15 boxpp's local image (`images.json`) and DigitalOcean default are 18 too; the local volume is a new one, mounted where 18's image wants it | The lock-manager waits are gone for free | Stay on 16 |
| **2026-12-14. Where the non-linear latency comes from**: staging's 2-vCPU database serves about 500 req/s (≈430 postings/s). Below that p99 stays under 400 ms (rate 60: 390 req/s, p99 393 ms); above it the excess queues for the whole test, so p99 measures the queue (rate 100: p99 3–4 s). Per second, 10–20 of the database's connections sat idle inside a transaction (waiting for the pod's next statement while holding account locks) and the rest on CPU or `BufferContent`/`MultiXact*` waits: concurrent foreign-key checks take key-share locks on the same few catalog rows, which become multixacts. Experiment, rate 100: without the 7 catalog foreign keys and with `ledger_account` at fillfactor 80 (HOT balance updates 65% → 80%), 499 req/s against 431, the write statement 8.4 ms against 12.4 ms, no multixacts. Open: keep the catalog foreign keys (the rule "its column is a foreign key to it") or check catalog values in the code only | Numbers to decide on | — |
| **2026-12-14. BEGIN and COMMIT ride with the statements** (libpq pipeline mode, `PostgresTx`): BEGIN and the lock timeout go with the first statement, COMMIT with the journal entry's write, so a posting is three round trips instead of five and its accounts are locked one round trip less. `commit()` after the write only confirms it | Lock hold time is what the waiting postings queue behind | One statement per round trip |
| **2026-12-14. One migration** (`20261214220000_ledger.sql`): every migration written while the ledger was built collapsed into one, the whole schema plus the catalog rows (generated between markers by `ledger_seed_sql`, which replaces the seed, enum-values and notes migrations); nothing is in production. Staging's database was rebuilt from it | A history of renames nobody will replay; one file reads as the schema | Keep the chain until production |
| **2026-12-14. `ledger_replica` is a second postgres resource**: reconciliation reads it and saves checkpoints on `ledger` (`Reconciler` takes a reader and a checkpoint writer). It has no `db/` folder, so boxpp neither migrates it nor generates tables for it; the environment says what it is (locally the `ledger` database itself, on DigitalOcean a read-only node) | Reconcile's scans off the primary; the code knows only two databases, not which copies which | A replica flag in the spec; a replica pool inside boxpp's PostgresClient |
| **2026-12-14. DigitalOcean Kubernetes** (`infra/digitalocean/`, its README): two Terraform stacks (`cloud`: VPC, DOKS with an autoscaling node pool, registry, managed PostgreSQL behind PgBouncer; `k8s`: the service from boxpp's `kubernetes/service-environment`). Pods scale on CPU (HPA 2..6, 500m requested each, measured), nodes 2..4; RabbitMQ runs in the cluster (one node, a volume); the service is ClusterIP only; `chron/reconcile` runs in one separate pod (`base.chron_enabled`, a new optional boxpp setting); migrations are a Job before the rolling update, by `ledger_owner`, and the service's `ledger` user gets rows only; the image is built for amd64 by a GitHub workflow | The database is the ceiling and doesn't autoscale, so the pods' ceiling follows it; DigitalOcean has no managed RabbitMQ; nothing outside the cluster calls the ledger yet; a Mac builds arm64 | Helm charts applied by CI; RabbitMQ via its operator or a hosted service; a lock instead of a chron pod; a public load balancer |
| **2026-12-16. boxpp's storage layer** (boxpp PR #29): the storage answers `boxpp::StorageResult` with boxpp's `StorageErrorType` (the ledger's own result and fault are gone), its queries run in `boxpp::guardedPostgres`, rows read through boxpp's `PostgresRows` / `PostgresColumns`, and its connections are boxpp's `PostgresConnectionGuard`, lent by a `PostgresConnectionGuard::Lender` (`lentConnection`, `onLentConnection`): the `Lease` struct and `withConnection` are gone, and a pool that lends nothing is Unavailable, "postgres 'ledger' is not connected". `PostgresTx` stays the ledger's own runner (BEGIN and COMMIT pipelined) | The three services share one storage vocabulary and one sqlpp11 catch | A ledger-only result type and lease |

## Open questions

1. **How do account_service and the ledger stay consistent?** The ledger's design has
   `postInTransaction`: account_service writes its rows and the journal entry in one database
   transaction. With the ledger in its own PostgreSQL that is no longer possible. The options:
   - an outbox in account_service plus idempotent postings here (the API already supports it);
   - the ledger as a library inside account_service, on its database;
   - the ledger as the system of record, with account_service reading balances from it.

   This is the main architectural decision left.
2. ~~**Reconciliation with several instances**~~: settled by the cloud deployment's single chron
   pod (`base.chron_enabled`, see the decisions).
3. **Not done in the library** (from `src/README.md`):
   - compensation for a rejected casino bet;
   - `WinLossFinalization` as its own reason;
   - `PokerHandSettled` from the game server's transfers;
   - reason allow-lists per operation;
   - per-table grants (the cloud deployment's service user may change rows of every table; the
     append-only triggers guard the journal);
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
| Add or change a posting rule | `src/service/<LedgerOperation>.cpp` (`LedgerService::plan<LedgerOperation>`), with a test in `tests/` |
| Change the schema | a new migration in `db/ledger/migrations`, then `tools/boxpp db snapshot examples/ledger_service` |
| Change the chart | `src/logic/operations/chart/StandardCatalog.cpp`, then regenerate the seed and the protocol enums (see `src/README.md`) |
