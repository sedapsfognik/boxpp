# One shape for every boxpp service (proposal)

Status: **accepted 2026-12-15** with the owner's answers ("Decisions" at the end), the outbox design
(section 7) included. The storage consolidation (PR #16) fits this design.

## The goal

A boxpp service is three layers:

```
 triggers (generated)          business logic (written, reviewed)        storage (AI-written)
 BOXPP_HTTP / RMQ / WS / TG /   one service class: every operation         one storage class (+ its
 CHRON handlers: validated      the service can do, as methods that        transaction): every read and
 models in, an answer out       take and return generated models           write, generated models only
```

- **Triggers** are thin: call one method of the service, turn its result into the transport's answer.
- **The service class is the one entry point to the business logic.** It holds everything it needs
  as members (its settings, its storage, its clients, its domain objects); nothing is global.
- **Storage** is one class with every read the service may ever need, plus a transaction class for
  writes that must commit together. Written by AI, performance-tested, always returning the generated
  `…Data` models.
- **Every service has exactly the same shape**; what differs is only the business logic. Anything two
  services write the same way moves into boxpp's base service.

## Today: three services, three shapes

| | demo | ledger | billing |
| --- | --- | --- | --- |
| Where the logic is | in the handlers | the `ledger/` library behind `glue/` | ~40 folders of free functions |
| How a handler reaches it | `*this` (the service) + free `demo::storage::` functions | globals `engine()`, `runningLedger()` | global `billing_service::app()` |
| Settings | generated `serviceSettings()` | generated `serviceSettings()` | a second file (`billing.json`) + `configure()` global |
| Storage | free functions taking the service | **one class** (`Storage` + `StorageTx`, Postgres + memory) | `BillingStorage` + ~20 files of free functions |
| Clients | — | — | built by hand in `Billing.cpp` |
| Error → answer | inline | `glue/Receipts`, `RmqAnswers` | `glue/FailureAnswer` |

## The proposal

### 1. The service class: generated base, written business logic

The spec generates `<Name>Base : boxpp::BaseService` (today's generated `<Name>` class, renamed): the
resources, the typed settings, the clients, the routes. The team writes one class on top of it:

```cpp
// src/service/LedgerService.hpp — the ledger's business logic: every operation, one entry point.
class LedgerService final : public LedgerServiceBase
{
public:
  explicit LedgerService(Settings::CPtr settings) noexcept;

  // One method per operation, named like the trigger's operationId.
  Receipt casinoBetPlaced(const CasinoBetPlaced& request) noexcept;
  Receipt depositApproved(const DepositApproved& request) noexcept;
  boxpp::ServiceResult<PlayerBalances> getPlayerBalances(const PlayerId& player) noexcept;
  // …

protected:
  bool onInit() noexcept override;        // checks only (the chart against the database); no construction

private:
  LedgerStorage storage_;                 // the one storage (section 3)
  ledger::Chart chart_;                   // domain objects the logic uses
};
```

- `getSettings()` is the base's (from the spec's `settings: <Model>`), never a global. Billing's second
  settings file goes into its spec's `settings:` model.
- Members are built in the constructor and never "before start": the storage holds the service's
  resource handle and takes a connection per call, so there is no nullable engine and no
  `startLedger()` / `configure()`.
- `main()` constructs the service object and calls `start()`; that object is the only owner of
  everything.

### 2. Triggers receive the service

```cpp
BOXPP_HTTP(LedgerService, LedgerService& service, CasinoBetPlaced items)
{
  return Result::multiStatus(service.eachOf(items, &LedgerService::casinoBetPlaced));
}

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.payplayDepositWebhook(request));
}
```

- The handler gets the service as an explicit first parameter (`Service& service`, the same
  `Model kind` form as every other parameter). Today a handler is a member of a struct derived from
  the service, reached by `reinterpret_cast` (`asRouteHelper`), which is formally undefined behaviour
  and why route helpers "must stay empty"; a plain function with a `service` parameter removes both.
  (Alternative: keep `this`. I recommend the explicit parameter: it reads like the rest of the
  parameters and greps.)
- The body only calls the service and maps the result: no storage, no SQL, no logic.

### 3. Storage: one class, AI-written, models only

```cpp
// src/storage/LedgerStorage.hpp — every read the ledger needs; a transaction for what commits together.
class LedgerStorage
{
public:
  explicit LedgerStorage(boxpp::PostgresResource& database) noexcept;

  boxpp::ServiceResult<std::optional<AccountData>> account(const AccountId& id) noexcept;
  boxpp::ServiceResult<std::vector<TransferData>> getTransfers(const AccountId& account, std::uint64_t limit) noexcept;
  // … every read, one class, however long

  boxpp::ServiceResult<LedgerStorageTx> begin() noexcept;   // the writes that commit together
};
```

- One header, one implementation, however large: the storage is written by AI and always goes
  through the performance tests, so its size isn't reviewed, only its contract.
- It takes and returns only generated models (`…Data`, requests, strong types): no rows, no tuples,
  no raw SQL types leave it.
- An abstract interface with a PostgreSQL and an in-memory implementation where a service wants the
  oracle tests (the ledger has both today; billing and the demo don't need the in-memory one yet).

### 4. One error model, one way to answer

- boxpp gets one failure model in its own spec (`ServiceError`: a `ServiceErrorType` — BadRequest, NotFound,
  Conflict, Unavailable, Upstream, Internal — a code and a message) and `boxpp::ServiceResult<T>` (a value or a
  `ServiceError`). Billing's `BillingFailure`/`ServiceResult` and the ledger's `Result`/`StorageResult` become it.
- Every generated `Result` gets `Result::of(outcome)`: the value as the 2xx, the failure as the status
  its kind maps to, when the spec declares it (else 500, logged). That replaces billing's
  `answerFailure`, the ledger's receipt/RMQ answer glue and the demo's inline mapping.

### 5. What moves into boxpp's base service

Each of these is written today in two services, differently:

| Generic piece | Today | In boxpp |
| --- | --- | --- |
| Clients of other services | billing builds each by hand over one `CurlTransport` | the base owns the shared transport (`clientTransport()`); the service's settings model names each called service as a `ClientSettings` field, and the service holds its generated client as a `const` member built from it (owner, 2026-12-15: no `clients:` resources) |
| A service's own settings | ledger: spec `settings:`; billing: a second JSON file | spec `settings:` everywhere |
| SQL transaction boundary | ledger `SqlppBoundary`, billing `BillingTx`/`Run`: both catch sqlpp11 around a transaction | `boxpp::SqlTransaction` (begin, guarded work, commit/rollback, lock timeout) |
| ServiceError + answers | three versions (section 4) | `boxpp::ServiceError`, `ServiceResult<T>`, `Result::of` |
| A batch's 207 answer | ledger `postEach` | `Result::multiStatus` over a per-item method |
| Outbox (write with the row, deliver after commit, retry on chron) | billing `ledger_posting`, `event_outbox` | later, once a second service needs it |

### 6. The layout every service has

```
<service>/
  protocol/spec/…                 the contract (unchanged)
  db/<resource>/…                 migrations, schema.sql (unchanged)
  src/service/<Name>.hpp / .cpp   the service class: the business logic's entry point
  src/service/<Operation>.cpp     one per operation: the method (the shell) and its pure static functions
  src/storage/<Name>Storage…      the storage (+ Tx; + Memory where tested against an oracle)
  src/logic/…                     pure code operations share (the ledger's core and chart)
  src/psps/…                      an integration the service holds (billing's providers)
  src/triggers/<Endpoint>.cpp     one trigger per endpoint, a few lines each
  main.cpp                        constructs the service, start()
```

No `glue/` folder: what is in it today is either the service class (lifetime, app object) or boxpp
(answers, batches).

### 7. The outbox, in boxpp (superseded by OUTBOX.md: at-least-once delivery as a way to call)

Billing has two (`ledger_posting`: postings it owes the ledger; `event_outbox`: RabbitMQ events). Both
are the same pattern: a row written in the transaction that causes it, delivered right after the
commit, retried by a chron job until delivered, a refusal recorded. boxpp gets it once:

```yaml
# The service spec: one key per outbox.
outbox/ledger_postings:
  database: billing             # the postgres resource that holds it (a table `ledger_postings_outbox`)
  retry: {every: 5s, batch: 50} # a generated chron job delivers what is pending
outbox/events:
  database: billing
  publish: {connection: events, exchange: billing.events}   # boxpp delivers it: topic = routing key
  retry: {every: 2s, batch: 100}
```

- **The table** is boxpp's, the same columns everywhere (id, topic, payload JSON, status, attempts,
  last_error, created_at, delivered_at): the service's migration creates it from a template
  (`tools/boxpp db new … --outbox ledger_postings`), so the schema snapshot and sqlpp11 table stay the
  service's.
- **Writing** happens inside the storage transaction: `tx.outbox(ledgerPostings).add(topic, model)`, the
  model written as JSON, through boxpp's `SqlTransaction` (section 5), so it commits with the row that
  causes it.
- **Delivering:**
  - an outbox with `publish:` is delivered by boxpp to RabbitMQ (no service code);
  - any other outbox calls the service's override
    `DeliveryVerdict deliverLedgerPostings(const OutboxMessage& message)`
    (generated as a pure virtual on `<Name>Base`), answering Delivered, Retry or Refused. A refusal
    calls `onLedgerPostingsRefused(tx, message, reason)` in the transaction that records it, where
    billing closes the refused withdrawal hold today.
  - `service.outboxLedgerPostings().deliverNow(ids)` delivers right after the commit; the generated
    chron job delivers what is still pending, oldest first, `FOR UPDATE SKIP LOCKED`.

## Order of work

1. boxpp: the explicit `Service& service` handler parameter, `<Name>Base` naming, `ServiceError` /
   `ServiceResult` / `Result::of`, `clients:` resources, `SqlTransaction`. Demo first, as the reference.
2. Ledger: `LedgerService` holds the engine's pieces; `glue/` goes; operations become its methods.
3. Billing: `BillingService` absorbs `Billing` and the free functions' entry points; settings into the
   spec; PSP integrations stay as members.

Each step is its own PR, behaviour unchanged, every build green.

## Decisions (the owner, 2026-12-15)

1. **The service class's methods are split over several `.cpp` files, one per operation**
   (`src/service/<Operation>.cpp`, since 2026-12-17; by area before), one header: the class is the one
   entry point.
2. **Triggers receive the service as an explicit parameter** (`LedgerService& service`), first.
3. **An in-memory storage is test code**: it lives in the service's `tests/`, never in its sources (the
   ledger's moved to `tests/support/MemoryStorage*`).
4. **The outbox goes into boxpp now** (section 7).

## Stages

1. The shape: the `service` parameter (no more route helpers), `<Name>Base` + the written `<Name>`,
   `boxpp::ServiceError` / `ServiceResult<T>` / `Result::of`; the demo, the ledger and billing moved onto it.
2. What boxpp takes over: `clients:` resources, `SqlTransaction`, the outbox, the 207 batch answer,
   billing's settings into its spec.
