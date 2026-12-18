---
paths:
  - "service/**"
  - "examples/**/src/**"
  - "examples/**/main.cpp"
---

# Service runtime (`boxpp::service`, C++20)

The runtime underlies every service. Before you change a public symbol, a
macro or the settings contract, say which services break, and prefer backward-compatible changes.
Trust `service/src/boxpp/service/BaseService.cpp` over any prose.

## Shape (`examples/demo_service` is the reference)

A service is three layers: the triggers (one handler file per endpoint), the business logic (one
class the team writes) and the storage (one class, below). Each has its folder under `src/`, and the
logic's pure code one more:

| Folder | Holds |
| --- | --- |
| `src/service/` | `<Name>.hpp`, the one service header; `<Name>.cpp` (construction, `onInit()`, `onShutdown()`, what every operation shares); one `<Operation>.cpp` per method a trigger calls |
| `src/triggers/` | one handler per endpoint (`Http*`, `Ws*`, `Rmq*`, `Tg*`, `Chron*`), each calling one service method |
| `src/storage/` | the one door to the data (below) |
| `src/logic/` | pure code several operations share: a domain's vocabulary, money arithmetic, the ledger's chart. No I/O |

A service may add a folder for an integration it holds (billing's `src/psps/`, one per payment provider).

**An operation is one file, the shell around pure functions** ("functional core, imperative shell", Gary
Bernhardt; Mark Seemann's "impureim sandwich"). `src/service/<Operation>.cpp` holds the method a trigger
calls and, below it, that operation's pure functions, so a reviewer reads the request, the storage and
the calls to other services, and the decision, in one place:

- The method is the shell: it takes the request apart, reads the storage, calls the services it needs,
  hands what it got to the pure functions, writes what they decided and answers. It has few branches of
  its own.
- The pure functions are `static` members of the service class, declared in its header (so tests call
  them, `LedgerService::planDepositApproved(request)`) and defined in the operation's file. Being static,
  they can't reach `this`: they take values only (models, strong types, rows already read, another
  service's answer, the time as a value) and return a value (a decision, rows to write, a journal entry).
  Never the service, the storage, a client or a clock. Each is unit-tested as a black box.
- The shell's steps (a write in a transaction, a call to another service, a payout) are private `static`
  members too, taking what they work with (the transaction, the storage, the settings, a client, the
  providers' integrations), never the service. A step one operation uses is defined in that operation's
  file; one several operations share in its own file, `src/service/<Step>.cpp` (billing's `ApproveLocked`,
  `RequestRows`). A small pure helper is a public static member like the operation's decisions.
- An operation with no decision (a read that answers what the storage gave) has no pure function: a
  forwarder adds nothing. One that decides more than once is several shell steps, each around its own
  pure function; when the I/O is a loop, the pure function returns the plan and the shell carries it out.

- The spec `name: <Name>` generates `<Name>Base : public boxpp::BaseService`
  (`<Name>Base.hpp` / `.cpp`): `using SettingsModel` (the settings model, below), `getSettings()`, a
  typed accessor per declared resource, the `setup*Routes()` functions and
  `using GeneratedBase = <Name>Base`. Its constructor is protected and takes the settings model, and
  it leaves `onInit()` / `onShutdown()` pure, so it is never constructed on its own.
- The team writes `class <Name> final : public <Name>Base` (`src/service/<Name>.hpp`, its methods in
  `src/service/<Name>.cpp` and one `src/service/<Operation>.cpp` per operation, above): the one entry
  point to the business logic. It holds what the logic needs as members (its storage, its domain objects), built in its
  constructor, where `getSettings()` and every resource's settings are already
  there (a member keeps the base and takes a resource per call, since the connections exist only
  after `start()`); there is no member that is only valid after `onInit()`. It overrides `onInit()`
  / `onShutdown()`, and has one method
  per operation, taking and returning generated models (`boxpp::ServiceResult<T>` where it may fail).
  Nothing a handler reaches is global.
- **The settings are one model, valid by construction.** boxpp generates `<Name>SettingsBase` from the
  spec's `resources:` (`base` and a required field per resource, `<name>_<kind>`: `public_http`,
  `orders_postgres`, `bus_rmq`; `spec/settings.py`); the spec's `settings: <Model>` derives from it
  and adds the service's own fields, or the generated one is used as it is. The settings JSON is that
  model, flat. Settings models refuse a key they have no field for (`unknownField`), so a missing,
  misspelt or leftover resource fails the read. The generated base reads it (`readSettings(json)`);
  the written class is built from the model (`BillingService(const BillingSettings&)`): no second
  check, no name matching, nothing to build "later".
- **`main()` is boxpp's**: `return boxpp::runService<<Name>>(argc, argv);` (`RunService.hpp`, the
  non-template parts in `detail/ServiceMain.cpp`). It takes `<program> <settings.json>`, reads the
  settings, initialises libcurl, builds the service, `start()`s it and destroys it before libcurl's
  cleanup; 0 after a clean shutdown, 1 with the reason on stderr (usage, an unreadable file, refused
  settings, a failed start). A service's `main.cpp` is that one line.
- The generated base hands `BaseService` each resource's settings by name from its typed field
  (`resourcesOf()`, a `boxpp::ServiceResources`: pointers that share the model), and keeps the model:
  `getSettings()`.
- `BaseService` owns every resource: the HTTP servers (`HttpServiceBase`, one per
  `resources.http` name), MySQL, PostgreSQL, Redis, RabbitMQ, the WebSocket
  servers, the Telegram bots and the chron scheduler, and the one HTTP transport
  (`clientTransport()`, a `CurlTransport`: kept-alive connections) every client of the service
  shares.
- **Clients of the services it calls are built from their settings, nothing else.** The service's
  settings model names each service it calls as a `ClientSettings` field (`base_url`, optional
  `api_key`, `timeout`; billing's `ledger_admin: ClientSettings`), so a missing one fails the settings'
  read like any field. The written class holds each generated client (`<Service><Server>Client`, `boxpp
  cpp-client` from the called service's spec) as a `const` member built in its constructor:
  `ledgerAdmin_(clientTransport(), settings.ledgerAdmin())`. The client puts the key where
  the called spec's `auth:` says; a client of a server with a `jwt(…)` endpoint also takes a JWT
  provider. A client the spec can't express (a provider's API behind a signing transport) is built the
  same way, over a transport that wraps `clientTransport()`, never over one of its own.
- **A member is immutable after construction or synchronizes itself.** Every transport's threads call
  the one service object at once, so what the class holds is either never changed after its constructor
  (the generated clients, whose methods are `const` and only read what the constructor set, over the
  thread-safe `clientTransport()`; the storage; the settings) or guards its own state with a mutex or an
  atomic (a cache). No `thread_local`.

## Resources (`ServiceResources.hpp`, `NamedResources.hpp`)

- Spec `resources:` ↔ settings: one required field of the settings model per declared name,
  `<name>_<kind>` (read as `getSettings().<name><Kind>()`: `notes_postgres` → `notesPostgres()`), typed by the kind (`HttpSettings`, `DbSettings`,
  `RedisSettings`, `RmqSettings`, `WsSettings`, `TgBotSettings`; no `name:` inside).
- The generated accessors are the base's: `getNotesPostgres()`, `getCacheRedis()`, `getAdminHttp()`,
  `getBusRmq()`, `getPublicWs()`, `getMainTgBot()`. The storage and the service class use them; a Telegram
  handler replies through its bot's (`service.getMainTgBot()` for `tgbot/main/…`).
- `BaseService.hpp` and the generated base's header only declare the resource
  types (the resources live behind pointers): a file that uses a resource includes
  its client header. Keep it that way; every endpoint includes the service header,
  and the clients bring Pistache, sqlpp11, redis++, AMQP-CPP and Beast with them.
- `getPostgres("notes")` and the other string lookups exist for the runtime itself.
  An unknown name, or a resource used before `start()` created it, is `boxpp::fatal`.
- Each endpoint uses its own resource's settings: an HTTP server's API key, JWT key
  and log flags; the WS and Telegram log flags.

## `start()` and `stop()` (in `BaseService.cpp`)

`start()` runs these steps in order:

1. Lifecycle (crash handler, signals).
2. Logs the settings, without secrets (the model was valid before the service was built, above).
3. **Connects** (`connect()`): MySQL, then PostgreSQL, then Redis, then RabbitMQ (connected, its
   event loop not running yet); creates the WebSocket and HTTP servers and the Telegram bots without
   serving; registers the chron jobs (`setupChronRoutes()`, not started).
4. **`onInit()`**: the service's checks, with every connection up and **nothing served yet**, so no
   request, message, command or job reaches a service whose checks failed. False stops it.
5. **Serves** (`serve()`): RabbitMQ `setupRmqRoutes()` and each loop; WebSocket `setupWsRoutes()` and
   start; Telegram `setupTgBotRoutes()` and start (a failed `getMe` fails); HTTP `setupHttpRoutes()`,
   then `init` and `start` each server (`serveThreaded`, non-blocking).
6. The chron scheduler starts, so a job (`runOnStart` included) sees what `onInit()` prepared,
   unless `base.chron_enabled` is false: with several replicas, exactly one instance runs the jobs.
7. Waits for a signal, then calls `stop()`.

Any failure returns `false`. Never add a path that logs an error and carries on.

`stop()` is idempotent and calls **`onShutdown()` first**, while everything is
alive. It then stops the bots, RMQ, WS, HTTP and chron, disconnects
Redis/MySQL/PostgreSQL, and cleans up the lifecycle. Each resource joins its own
threads in its destructor, so a half-done `start()` needs no cleanup.

## Handlers

Every handler macro's first parameter is the service, `<Name>& service` (the written class),
written like the others; the handler is a plain function that calls one method of it and answers
the result: no storage, no SQL, no logic in it.

| Transport | Handler macro (in `src/triggers/<Endpoint>.cpp`) | Returns |
| --- | --- | --- |
| HTTP | `BOXPP_HTTP(S, S& service[, Model kind]…)`, up to four after the service, each written like a C++ parameter; kinds `request` (the request as received, first after the service), `body`, `items` (a `json::array<Model>` body), `headers`, `query` (query string + path parameters), `multipart` | `Result`, the endpoint's generated result: `Result::of(outcome)`, or one constructor per declared status (`Result::ok(…)`, `Result::notFound("…")`) |
| WebSocket | `BOXPP_WS(S, S& service, Model body)` | `Result`, `boxpp::WsResult<T>` (`of(outcome)`, `makeError(msg, code)`) |
| RabbitMQ | `BOXPP_RMQ(S, S& service, Model body)` | `Result`, `boxpp::RmqResult<T>`, or `boxpp::RmqAck` without `response:` (`of(outcome)`; `makeError` nacks without requeue; `makeRetry`, a transient failure of an idempotent handler, nacks and requeues) |
| Telegram | `BOXPP_TG_MESSAGE(S, S& service, boxpp::TgMessage msg, Model model)`, or `BOXPP_TG_MESSAGE(S, S& service, boxpp::TgMessage msg)` | nothing; reply through the key's bot, `service.getMainTgBot().sendMessage(msg.chatId, …)` |
| Chron | `BOXPP_CHRON(S, S& service)` | `boxpp::ChronResult` (`of(outcome)`, `ok()`, `error(reason)`) |

Every handler macro writes its parameters like C++ ones, `Model kind`, the kind being the parameter's
name from a fixed set per transport (`RouteMacros.hpp`, `BOXPP_SPLIT_`); a word that isn't one doesn't
compile. The first is checked (`BOXPP_CHECK_SERVICE_`): it must be `S&` named `service`.

**The shape of a handler** (`<Kind>RouteMacros.hpp`): the macro declares the handler as a plain,
file-local (`static`) function named after the line (`httpHandler_42`) taking `S& service` and the
other parameters, declares `Result` for its body (HTTP, WebSocket, RabbitMQ), and registers the route
for `S::GeneratedBase` (what the generated `setup*Routes()` binds); the route function gets the
`boxpp::BaseService&`, `static_cast`s it to `S&` (main constructs only the written class) and calls
the handler. Handlers keep `[[maybe_unused]]` on their parameters. Nothing derives from the service
and nothing is `reinterpret_cast`.

**Errors are values: `boxpp::ServiceError` and `boxpp::ServiceResult<T>`.** boxpp's own models
(`service/spec/`: `ServiceError` — `type`, optional `code`, `message` — and the enum `ServiceErrorType`:
BadRequest, NotFound, Conflict, Unavailable, BadGateway, Internal) are generated in namespace `boxpp`
into `boxpp_service_models` (`service/CMakeLists.txt`). `<boxpp/service/ServiceErrors.hpp>` holds the
builders (`boxpp::notFound(message[, code])`, …), `errorStatus(type)` (400, 404, 409, 503, 502,
500) and `errorText`; `<boxpp/service/ServiceResult.hpp>` the value-or-error (`of`, `ofError`, `ok()`,
`value`, `error`; `ServiceResult<void>` for no value; `of(StorageResult)` answers a storage call (`asServiceError`); `of(CreateResult)` makes a refused model an
Internal error, and is a template so that a braced `of({})` is always `of(T)`). Each transport's result answers one: the generated HTTP `Result::of(result)` /
`Result::ofError(error)` answer the status the error's type maps to **only when the endpoint declares it**
(`json::Error`, with the message and code, or `none`), otherwise boxpp's 500 with the error logged
(an Internal error always); `WsResult::of` / `ofError` reply with the type's status as the code (an
Internal one as "internal error", logged); `RmqResult::of` / `ofError` retry an Unavailable (503) or a BadGateway
(502) error and nack every other; `ChronResult::of` logs it as the job's error. Never add a mapping from an error to
a status in a service: it is `errorStatus`'s.

**Errors in one line: the result macros** (`ResultMacros.hpp`, decided 2026-12-18,
docs/proposals/ERROR_MACROS.md). A call that may fail is one line, its status written where it is decided:
`const auto rows = TRY(getStorage().getAllPlayerRows(player));`,
`const auto latestRowLocked = OR_404(tx.getLatestRowLocked(uuid), [code,] "transaction not found …");`,
`const auto answer = TRY(integration->approve(…));`, `TRY(tx.lockPlayerDeposits(player));`
(the guide, with every shape and the services' examples: docs/RESULT_MACROS.md). `TRY` is "the call must get through": a storage call that failed
answers 503; a call to another boxpp service that failed (its generated client's `ServiceClientResult` /
`ServiceClientVoidResult`) answers by boxpp's contract between services (decided 2026-12-18,
docs/proposals/ERROR_MACROS.md, 12–17): its 4xx, 404 included, 500 (we sent what it refuses: our bug, a
wrong key, versions out of step; RabbitMQ doesn't retry it), its 5xx, no answer or a body that didn't read
502 (a service we depend on failed; RabbitMQ retries it); our own function's failure (a `ServiceResult`, a
step's refusal) passes on with the status it chose; and the value is as it was given (an optional stays
optional, a write gives nothing). `OR_<status>` is `TRY` and then a value: an empty optional or an empty
array, another service's `null` (`json::optional<Model>`) or `[]` too, answers that status, so the number
is only ever the answer for no value. Which status a missing record answers (a read `null`, a command 404,
a record our own data points at 500) and the status of every other cause: `spec-dialect.md`, "Decided".
A third party's client (`third_party: true`, `ClientResult`) doesn't
compile with them: its rules are still to decide. boxpp's `TRY` replaces Pistache's (`pistache/common.h`, read first through the precompiled
runtime headers; `ResultMacros.hpp` says why). They return a `boxpp::Failure` (`Failure.hpp`), which
becomes the enclosing `ServiceResult<T>` or `std::optional<ServiceError>`; inside a transaction's work
that return rolls it back. The value macros are GCC/Clang statement expressions (`({ … })`), so boxpp
builds with those two. Never write `if (!x.ok()) { return …::ofError(…); }` for a call a macro covers.

**A batch is answered item by item: `boxpp::eachOf`** (`EachOf.hpp`). A list body (`items`) whose
2xx is a 207 is `Result::multiStatus(boxpp::eachOf(service, items, &S::operation))`: one answer per
item, in order, from the service's per-item method; an empty item (never, once validated) answers the
service's `emptyItemAnswer()`. A service never writes its own loop for it.

**Handler bodies return errors and never try/catch; a guard catches what escapes.** A handler
returns its transport's error (`Result::of(outcome)`, `Result::<status>(…)`, `WsResult::makeError`,
`RmqResult::makeError` / `makeRetry`, `ChronResult::error`, a Telegram reply), and what it calls
returns errors as values (the storage class catches its driver at the boundary, `cpp-code.md`,
"No throw"). Every macro still runs the body through `boxpp::guardHandler` (`HandlerGuard.hpp`;
HTTP: around the typed handler and the raw route): an exception that escapes is logged and
becomes the transport's error — HTTP 500, a WebSocket 500 reply, a nacked message, a Telegram
"something went wrong" reply, a failed job — so one request's bug never stops the service. The
text is logged, never sent. Handlers are not `noexcept` for that reason. A result boxpp can't
send (a null or refused model, a serialization error) is the same 500 / reply / nack. Validation is never written in a handler either: the
body is already a valid model, so a rule belongs in the spec (a type, a constraint,
an enum).

Each transport has the same pieces, in its folder (`http/`, `ws/`, `rmq/`, `telegram/`,
`chron/`):

- `<Kind>RouteMacros.hpp`: the handler macro, as thin as it can be. It declares the handler (a
  plain function, above) and registers a `<Kind>Route` (a plain struct: `HttpRoute`, `WsRoute`, …)
  for `S::GeneratedBase` with `boxpp::registerRoute` (`RouteRegistry.hpp`); the route's function
  calls `<Kind>HandlerCall.hpp`.
- `<Kind>HandlerCall.hpp` (`.tpp` for the template, `.cpp` for the rest): validate the input,
  run the handler inside `guardHandler`, time it, answer.
- `<Kind>RouteBinding.hpp`: `boxpp::bind<Kind>Routes(service, routes…)`, which the generated
  `setup*Routes()` calls with `boxpp::registeredRoutes<<Name>Base, <Kind>Route>()`.

Shared: `RouteMacros.hpp` (token pasting, the service parameter's check), `RequestUuid.hpp`,
`DebugData.hpp`, `ModelSerialization.hpp` / `ModelFromJson.hpp` (models to and from JSON, the JSON
library compiled once in the runtime), `HandlerTiming.hpp`. Only the runtime's `.cpp` files and
`HttpServiceBase.hpp` include Pistache's router.

Method, path, type ids, commands and queues all come from the generated endpoint
header. Never repeat them in the `.cpp`. Everything in the `*RouteMacros.hpp`
headers but the handler macros themselves (`BOXPP_HTTP_DEFINE_`, `BOXPP_HTTP_VALIDATE_*`,
`BOXPP_*_CURRENT_*`…) is internal; endpoint files never call it.

## Storage: one door to the data

- **Each service has one storage class**, the only door to its data (plus a transaction class when
  writes must commit together): every database, Redis and file read or write is one of its members.
  The service class holds it as a member and its methods call it; handlers never do, and nothing
  sees SQL, a table, a Redis key, a connection or a pool. A new query is a new member, never a query beside it.
- **It takes and returns only generated models from the spec**, strong types and enums: a model
  only the storage holds is a `…Data` in `models/storage/` (`spec-dialect.md`, "Decided"). Rows
  are read straight into their model by its validator (boxpp's row and result readers), so what
  comes out is valid, and a stored value its model refuses is an error like an unreachable
  database. No hand-written row struct, tuple or raw integer id crosses it; errors are values
  (`CreateResult`, a result struct), the driver caught inside (`cpp-code.md`, "No throw").
- **The storage is written by AI and performance-tested**, so its size is not a concern: one
  header and one `.cpp` (with `detail/` helpers) may grow as large as the data needs. There is no
  storage spec or generator; the tables it uses are generated from the committed `schema.sql`.
- **A storage call answers a `boxpp::StorageResult<T>`** (`storage/StorageResult.hpp`, the library
  `boxpp_storage`, so a service's storage library links it without the runtime): the value, or a
  `boxpp::StorageError` — boxpp's own model (`service/spec/models/StorageError.yaml`), a
  `StorageErrorType` (Unavailable, Retryable, Duplicate, ConcurrencyViolation, Corrupt, Rejected) and a message —
  built with `storageError(type, message)` or `ofError(type, message)`, read with `valueOf` /
  `errorOf` (`StorageResultAccess.hpp`). `StorageResult<void>` is a call with no value (a write,
  COMMIT): `of()` or `ofError(…)`, checked with `ok()`. Business code reads a storage call through the
  result macros (above, "Errors in one line"): `const auto rows = TRY(getStorage().getRows(…));`, a
  write `TRY(tx.save(…));`; `ServiceResult<T>::of(storageResult)` is for an operation
  whose whole answer is one storage call. Through a macro a failed storage call answers 503; through `of` the error is what `asServiceError()` makes of its type
  (`ServiceErrors.hpp`): Unavailable, Retryable and Duplicate Unavailable, ConcurrencyViolation, Corrupt
  and Rejected Internal, the storage type the code. Never wrap a call whose value the code goes on with
  in a ServiceResult: it copies the value for nothing.
- **A storage borrows its connections through boxpp** (`storage/postgres/LentConnection.hpp`): its pool's
  lender is a `PostgresConnectionGuard::Lender` (`[&] { return getNotesPostgres().acquireConnection(); }`, a
  test's own pool), `lentConnection(database, lend)` takes a connection (Unavailable, `notConnected`, when there
  is none; what lending throws is caught), `onLentConnection<T>(database, lend, query)` runs one read or
  statement on it outside a transaction, and `SqlTransaction::outside<T>(lend, database, work)` gives the
  work a SqlTransaction that never begins (billing's reads through `BillingTx`). A storage writes no lending
  helper or "not connected" check of its own.
- **A PostgreSQL transaction is `boxpp::SqlTransaction`** (`databases/SqlTransaction.hpp`): a borrowed
  connection, `begin(lockTimeout)`, the statements through `run<T>()` / `guarded()`, `commit()` /
  `rollback()`, rolled back if dropped open, every call a `StorageResult`; begun
  with the service's `Outbox`, it writes at-least-once calls and delivers them after its commit (below). A
  storage never writes its own BEGIN/COMMIT runner or sqlpp11 catch around it (billing's
  `BillingStorage` uses it). The ledger's `PostgresTx` is the exception, on purpose: it sends BEGIN
  with its first statement and COMMIT with its last (libpq pipeline, one round trip each).
- **Rows are read by boxpp's generic readers** (`storage/postgres/PostgresRows.hpp`): `modelsFrom<V>`,
  `firstModel<V>`, `eachModel<V>`, `modelFrom<V>` read each row into the model validator `V` builds by
  column name (the columns carry the model's field names), `idFrom<Id>` a row id, and a row its model
  refuses is `corrupt(table, why)`. A storage hand-writes a row reader only for a column its model can't
  read as it is (billing's `player_payment_method.payment_account`, '' for none), and says why.
- **Values → columns are boxpp's** (`storage/postgres/PostgresColumns.hpp`): `bigintOf` (a strong
  number), `bigintsOf`, `bigintOrNull`, `exclusiveLowerBound`, `enumColumn` / `enumColumns` (an enum's
  number), `textOrNull`, `jsonArrayColumn` (a jsonb array of strong numbers), `microsecondsNow`, and for
  a hand-written reader `enumFromColumn` / `strongFromColumn`. A storage writes no converter of its own.
- **sqlpp11 is caught in one place: `boxpp::guardedPostgres<T>(database, work)`**
  (`storage/postgres/GuardedPostgres.hpp`, library `boxpp_storage_postgres`), which `SqlTransaction`
  and the ledger's storage both run their statements in. What it caught is a StorageError naming the
  database (`postgresError`): a broken or terminated connection or a lock timeout Unavailable, a deadlock or a
  serialization failure Retryable, a unique violation Duplicate, any other refused statement Rejected.
- **MySQL and Redis likewise**: `guardedMysql<T>(database, connection, work)` (`storage/mysql/`, library
  `boxpp_storage_mysql`; the type from the connection's `mysql_errno`: a duplicate key Duplicate, a
  deadlock Retryable, a client error or a lock wait timeout Unavailable, another server error Rejected) and
  `guardedRedis<T>(store, work)` (`storage/redis/`, `boxpp_storage_redis`: a reply error Rejected, an
  aborted WATCH Retryable, the rest Unavailable). A storage has no `try` of its own.
- Examples: `examples/demo_service/src/storage/DemoStorage.hpp` (one class over the generated
  base: PostgreSQL, MySQL and Redis; `DemoService::storage_`), and the ledger's `src/storage/engine/Storage.hpp` (`StorageReader`
  plus `begin()` → `StorageTx`), implemented for PostgreSQL and in memory, the memory one the
  oracle of its differential tests.

## At-least-once calls (`outbox/`, docs/proposals/OUTBOX.md)

- **A call made at least once is written, not sent**: `tx.atLeastOnce(client[, orderingKey]).<endpoint>(…)`
  on a `boxpp::SqlTransaction` (an `OutboxWriter`) returns the client's generated `<C>AtLeastOnce`, which
  writes the call in `boxpp_outbox` (`PostgresOutboxStore`, libpq with bound parameters: the table is
  boxpp's, never a service's sqlpp11 table) so it commits or rolls back with the business rows;
  `tx.atLeastOnce(rmqClient).publish(…)` the same for RabbitMQ. A stored call names its client and
  carries no credential: auth is applied when it is sent.
- **The service holds one `boxpp::Outbox`**, built in its constructor (`Outbox.hpp`: the lender of the
  database holding the calls, the `OutboxSettings` field of its settings, a generated `<C>Sender` per
  client it calls at least once; every RabbitMQ connection has its `RmqOutboxSender` already), and its
  storage begins every transaction with it (`SqlTransaction(guard, database, outbox)`). Writing a call on a
  transaction without it is `boxpp::fatal`.
- **Delivery is the standard transactional outbox: dispatch after the commit, a polling relay for the
  rest**, holding no connection while it sends. A transaction's calls are written in one multi-row INSERT just
  before its COMMIT (`SqlTransaction::commit`, `Outbox::write`), each its writer's for `OutboxSettings.lease`
  (a call written behind a pending one of its ordering key, from another transaction, is due now and left to
  the relay).
  `SqlTransaction::commit()` gives its connection back (`SqlTransaction::release`: nothing runs on that
  SqlTransaction after a commit that delivered calls) and sends the calls it holds in memory, right after
  COMMIT, on the request's thread (`Outbox::deliverAfterCommit`): no claim, no read. The verdicts go on a
  borrowed connection, one statement each: a delivered call is removed (DELETE by id), a refusal is its own
  transaction with `onRefused`. Never hold a transaction or a connection across a send: that is what
  exhausted billing's pool. The relay is boxpp's retry job (`boxpp_outbox` on the chron scheduler,
  registered by the Outbox's constructor; so `base.chron_enabled` governs it too): one statement claims the
  due calls, oldest first, `FOR UPDATE SKIP LOCKED`, only the oldest pending call of each key, a lease ahead;
  then the same send and record, again while a claim delivers some. A key's calls go in order (a batch stops
  a key at its first undelivered call), the backoff doubling up to `max_backoff`. A call never gives up on its
  own; past `loud_after` attempts each retry logs an error. `OutboxDelivery` holds that logic over an
  `OutboxStore` (tested in memory), a storage like any other: every call answers a `StorageResult` (a failed
  statement by its SQLSTATE, `postgresErrorType`, the faults `guardedPostgres` gives).
- **Verdicts** are `boxpp::Delivery` (`Deliveries.hpp`): `deliveryOf(status)` by default (2xx delivered;
  none, 5xx, 401, 403, 408, 429 retried; another 4xx refused), or for a 207 the service's
  `<C>Verdicts::getVerdictOf(answer)`. A refusal runs the service's `BaseService::onRefused(tx, call,
  refusal)` in the transaction that records it; its failure rolls both back and the call is sent again.

## HTTP invariants (`http/`: `HttpRouteBinding.cpp`, `HttpHandlerCall.hpp`, `HttpResponse.hpp`)

- The route lambda wraps Pistache's request in one `boxpp::HttpRequest`
  (`HttpRequest.hpp`) and everything after it reads that: the header map, a header,
  the request UUID, the client address, the query string, the form fields, the body.
  Each is read or parsed once per request, on first use. Never read Pistache's request
  again in a route macro, an auth check or a helper.
- A handler that needs the request as received (a webhook signed over its raw bytes or over form
  fields a model can't keep) takes it as the parameter kind `request`
  (`BOXPP_HTTP(S, S& service, boxpp::HttpRequest request, Hook body)`, first after the service): that same
  `HttpRequest`, not validated, beside the validated models. Everything a model can carry still comes as a model.
  (Added for examples/billing_service, 2026-12-14; awaiting the owner's review.)
- Each request runs **auth → validate → time → handle → send**. Keep that order:
  reordering it can bypass auth or drop the timing.
- Validation failures answer 400, auth failures 401, a handler that throws or a result boxpp can't send 500 and no route 404:
  boxpp's own statuses, each a JSON `Error` (`boxpp::httpErrorJson`, `{"error", "code"}`).
  Nothing in the runtime answers plain text.
- Every JSON response gets `debug_data` (`handlerFnMs`, `thread_id`). Consumers
  may rely on it.
- A handler returns its endpoint's generated `Result` (a `boxpp::HttpResponse`),
  made only through one static constructor per status the spec declares; its
  constructor is private, so a handler can't answer an undeclared status or body.
  Never add a public way to build an `HttpResponse` from a code; a `boxpp::ServiceError` becomes a status
  only through `Result::of` / `Result::failed`, and only a declared one.
- Connections stay open (`keepConnectionAlive`, `http/HttpKeepAlive.hpp`, called by the route
  binding before anything else): Pistache 0.4.25 answers `Connection: Close` to every request that
  sends no Connection header, which made every HTTP/1.1 client open a TCP connection per call. An
  HTTP/1.1 request without the header gets `Connection: keep-alive`; one that asks keeps its answer.
  With the server's optional `keep_alive_requests`, every that-many-th answer of a worker thread is
  `Connection: close`, so a connection lasts about that many requests and its client reconnects
  through the load balancer: otherwise a kept-alive client stays on the instance it first reached,
  and instances an autoscaler adds get none of its load.
- Requests are capped at 1 MiB (`maxRequestSize`). Changing that is a runtime
  decision, not a per-service tweak.
- An endpoint's `auth:` (`spec-dialect.md`) is its `AUTH_CHECK` (`HttpAuthMacros.hpp`): the credential
  read where the spec says (`HttpCredentials.hpp`: `headerCredential`, `queryCredential`,
  `bearerCredential`), then `authorizeKey` (`KeyAuthorization.hpp`: equal to the server's `api_key`)
  or `authorizeJwt` (`JwtAuthorization.hpp`: only the HMAC-SHA512 signature with `jwt_hs512key` and
  `exp`). Adding `iss`/`aud`/`alg` checks is a security change; don't do it in passing.
- **Header names are lowercase in code**: `HttpRequest::headers()` keys them lowercase and `header(name)`
  takes a lowercase name; every header a service sets or reads is written lowercase (`"x-signature"`,
  `{"authorization", "Bearer …"}`).

## Settings contract (`service/settings/*.yaml`)

- `service/settings/` holds the models a service's settings model is made of: `BaseSettings`, one per
  resource kind (`HttpSettings`, …, no `name`) `ClientSettings` (a service it calls) and `OutboxSettings` (how its at-least-once calls are retried: an `outbox` field of the service's settings model, given to its `boxpp::Outbox`). They are
  generated `--strict` (an unknown key is an error). There is no generic `Settings` aggregate: each
  service's model is generated from its spec. The generated headers exist only in the build tree
  (`boxpp_service_settings_codegen`).
- Adding an optional field is compatible. Adding a required field, or renaming,
  removing or retyping one, breaks every service's settings JSON
  (`examples/demo_service/config/`, the demo's Terraform). Call it out and update them.
- `boxpp_service_settings` must not depend on `boxpp_service`, or you get a link
  cycle.

## Threads, logging, failure

- `ServiceLifecycle` is a process singleton for signal routing; never construct
  a second one.
- `acquireConnection()` returns `std::optional<…ConnectionGuard>`: empty when the pool
  isn't connected; the caller returns its error. A leaked guard exhausts the pool, and
  `acquireConnection()` then blocks every other request. Let guards go out of scope.
- Every response goes out through `boxpp::sendHttp` (`HttpSending.hpp`), the one place
  that catches Pistache; `HttpServiceBase::init` / `start` return `false` (and `start()`
  fails) when Pistache can't bind or serve.
- `RmqClient`, `WsServer`, `TgBotClient` and `ChronScheduler` each run their own
  threads.
- **AMQP-CPP is called only on its connection's loop thread** (`RmqClient`, `rmq/RmqClient.cpp`): the
  consumers' callbacks, and the acks, nacks and response publishes they make, run there already; a
  `publish()` from any other thread (an outbox delivery on a request's thread) is handed to the loop
  thread, which wakes for it, and waits for it to be taken. Never call the channel or the connection
  from another thread: concurrent publishes interleave their frames and the broker closes the
  connection. While the channel is closed `publish()` answers false (the outbox retries).
- **A publish is confirmed**: the channel is in confirm mode, and `publish()` off the loop thread answers
  true only once the broker acked it (`RmqSettings.publish_timeout` at most); a nack, a lost channel or
  no ack in time answers false and the outbox sends it again, so a consumer may get a message twice. A
  publish on the loop thread (a consumer's response) can't wait for its own ack and answers whether it
  was sent.
- **A lost RabbitMQ connection comes back by itself**: the client records every exchange, queue,
  binding and consumer it declared, and when the broker closes the channel or the connection (or
  refuses it at start), its loop thread opens a new one after a backoff (`reconnect_first_backoff`,
  doubling to `reconnect_max_backoff`) and declares all of it again. The loop's timings are the
  connection's settings (`RmqSettings`), never constants.
- **The loop sleeps until there is work** (`RmqClient::eventLoop`): it blocks in libevent until the
  socket has something (a confirm, a delivery), a publish or `stop()` writes to its wake socket, or
  `loop_pause` passes (to notice a silently lost channel or a due reconnect). It never polls: an idle
  connection wakes once per `loop_pause`.
- The Telegram client sends and reads the Bot API only as models
  (`service/telegram/*.yaml`, `boxpp_service_telegram`), through their generated
  validators: no hand-read JSON, no try/catch. A field boxpp needs is required; the
  rest are `optional<…>`, so an answer Telegram is free to vary still validates.
- Log through `spdlog::info/warn/error`: `Logger` registers as the default. No
  other logging framework, and no ad-hoc loggers.
- **Never log secrets or full bodies.** Bodies in log lines go through
  `boxpp::bodyPreview` (`LogPreview.hpp`).
- There are no metrics, tracing, DLQ or circuit breakers in the runtime, and no retries but the
  at-least-once calls' (above). Don't claim them.
