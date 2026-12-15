# One shape for every boxpp service (proposal)

Status: **proposal, for the owner's review**. Nothing here is built yet; the storage consolidation
(part 1 of the same request) is being done separately and fits this design.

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
// src/LedgerService.hpp — the ledger's business logic: every operation, one entry point.
class LedgerService final : public LedgerServiceBase
{
public:
  explicit LedgerService(Settings::CPtr settings) noexcept;

  // One method per operation, named like the trigger's operationId.
  Receipt casinoBetPlaced(const CasinoBetPlaced& request) noexcept;
  Receipt depositApproved(const DepositApproved& request) noexcept;
  boxpp::Outcome<PlayerBalances> playerBalances(const PlayerId& player) noexcept;
  // …

protected:
  bool onInit() noexcept override;        // checks only (the chart against the database); no construction

private:
  LedgerStorage storage_;                 // the one storage (section 3)
  ledger::Chart chart_;                   // domain objects the logic uses
};
```

- `settings()` is the base's (from the spec's `settings: <Model>`), never a global. Billing's second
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

  boxpp::Outcome<std::optional<AccountData>> account(const AccountId& id) noexcept;
  boxpp::Outcome<std::vector<TransferData>> transfersOf(const AccountId& account, std::uint64_t limit) noexcept;
  // … every read, one class, however long

  boxpp::Outcome<LedgerStorageTx> begin() noexcept;   // the writes that commit together
};
```

- One header, one implementation, however large: the storage is written by AI and always goes
  through the performance tests, so its size isn't reviewed, only its contract.
- It takes and returns only generated models (`…Data`, requests, strong types): no rows, no tuples,
  no raw SQL types leave it.
- An abstract interface with a PostgreSQL and an in-memory implementation where a service wants the
  oracle tests (the ledger has both today; billing and the demo don't need the in-memory one yet).

### 4. One error model, one way to answer

- boxpp gets one failure model in its own spec (`Failure`: a `FailureKind` — BadRequest, NotFound,
  Conflict, Unavailable, Upstream, Internal — a code and a message) and `boxpp::Outcome<T>` (a value or a
  `Failure`). Billing's `BillingFailure`/`Outcome` and the ledger's `Result`/`StorageResult` become it.
- Every generated `Result` gets `Result::of(outcome)`: the value as the 2xx, the failure as the status
  its kind maps to, when the spec declares it (else 500, logged). That replaces billing's
  `answerFailure`, the ledger's receipt/RMQ answer glue and the demo's inline mapping.

### 5. What moves into boxpp's base service

Each of these is written today in two services, differently:

| Generic piece | Today | In boxpp |
| --- | --- | --- |
| Clients of other services | billing builds each by hand over one `CurlTransport` | a resource kind `clients: [ledger_admin, account_service]`; the base owns the shared transport and builds each generated client from its settings entry (base URL, key, timeout): `ledgerAdminClient()` |
| A service's own settings | ledger: spec `settings:`; billing: a second JSON file | spec `settings:` everywhere |
| SQL transaction boundary | ledger `SqlppBoundary`, billing `BillingTx`/`Run`: both catch sqlpp11 around a transaction | `boxpp::SqlTransaction` (begin, guarded work, commit/rollback, lock timeout) |
| Failure + answers | three versions (section 4) | `boxpp::Failure`, `Outcome<T>`, `Result::of` |
| A batch's 207 answer | ledger `postEach` | `Result::multiStatus` over a per-item method |
| Outbox (write with the row, deliver after commit, retry on chron) | billing `ledger_posting`, `event_outbox` | later, once a second service needs it |

### 6. The layout every service has

```
<service>/
  protocol/spec/…                 the contract (unchanged)
  db/<resource>/…                 migrations, schema.sql (unchanged)
  src/<Name>.hpp / .cpp           the service class: the business logic's entry point
  src/storage/<Name>Storage…      the storage (+ Tx; + Memory where tested against an oracle)
  src/<domain>/…                  domain objects the service holds (the ledger's chart and operations,
                                  billing's PSP integrations): members, never globals
  src/<Endpoint>.cpp              one trigger per endpoint, a few lines each
  main.cpp                        constructs the service, start()
```

No `glue/` folder: what is in it today is either the service class (lifetime, app object) or boxpp
(answers, batches).

## Order of work

1. boxpp: the explicit `Service& service` handler parameter, `<Name>Base` naming, `Failure` /
   `Outcome` / `Result::of`, `clients:` resources, `SqlTransaction`. Demo first, as the reference.
2. Ledger: `LedgerService` holds the engine's pieces; `glue/` goes; operations become its methods.
3. Billing: `BillingService` absorbs `Billing` and the free functions' entry points; settings into the
   spec; PSP integrations stay as members.

Each step is its own PR, behaviour unchanged, every build green.

## Questions for the owner

1. **"All business logic in one file"**: the entry points certainly (one header, one class). For the
   ledger's ~40 operations and billing's 14 PSPs, should the implementation also be one `.cpp`, or the
   class's methods split over a few `.cpp` files by area (e.g. `LedgerService.cpp`,
   `LedgerServiceCasino.cpp`)? The second breaks today's "a file is named after what it holds" only
   in the suffix. Domain objects behind the methods (planners, PSP integrations) stay their own classes
   either way.
2. **Explicit `service` parameter vs `this`** (section 2): I recommend the parameter.
3. **The in-memory storage**: keep it only for the ledger's differential tests, or require one per
   service?
4. **Outbox in boxpp now or later?** I'd wait for a second user.
