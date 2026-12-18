# The result macros: `TRY` and `OR_<status>`

A storage call, or a call into our own code, may fail. In boxpp that failure is a value
(`boxpp::StorageResult<T>`, `boxpp::ServiceResult<T>`), so every call used to be followed by an `if` that
checked it, converted its error and returned it. The result macros make each such call one line. The
status the client gets is written on that line.

```cpp
#include <boxpp/service/ResultMacros.hpp>

const auto allPlayerRows   = TRY(getStorage().getAllPlayerRows(player));
const auto latestRowLocked = OR_400(tx.getLatestRowLocked(uuid), billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuid.toString());
TRY(tx.lockPlayerDeposits(player));
```

The design and its history are in `docs/proposals/ERROR_MACROS.md` (decided 2026-12-17 and 2026-12-18).
The macros are in `service/src/boxpp/service/ResultMacros.hpp` and the parts they call in
`detail/ResultMacroParts`. The tests are `core/tests/service/ResultMacrosTest.cpp`.

## The two macros

| Macro | Reads as | The call failed | The call gave no value | Gives |
| --- | --- | --- | --- | --- |
| `TRY(call)` | the call must get through | a storage call: **503**; another of our services: **502** (its 5xx, no answer) or **500** (its 4xx); our own function: its error, unchanged | (not checked) | the value as the call gave it: an optional stays optional, an array may be empty, a write gives nothing |
| `OR_<status>(call, [code,] message)` | the call must get through **and** give a value | the same as `TRY` | **`<status>`**, with the code and the message (another service: it answered `null` or `[]`) | the value inside: the row, not an optional; the array, never empty |

`OR_400`, `OR_404`, `OR_409`, `OR_500` and `OR_502` exist. There is no `OR_503`. 503 is what *every* macro
answers when a storage call fails, and 502 what it answers when another service fails, so neither is
written (`OR_502` is for a call that got through and gave nothing where that means the other side failed).

## The rules

1. **A storage call that didn't get through answers 503.** It answers 503 always, whatever went wrong in
   the database: down, a deadlock, a lock timeout, a duplicate, a corrupt row, a refused statement. The
   error's message is the storage's message, and its code is the storage error's type (`Unavailable`,
   `Retryable`, `Duplicate`, `ConcurrencyViolation`, `Corrupt`, `Rejected`), so the log still says which.
2. **A call to another of our services that didn't get through answers by boxpp's contract between
   services** (decided 2026-12-18, docs/proposals/ERROR_MACROS.md, 12–17):
   - **its 5xx, no answer, or a 2xx whose body didn't read as its model: 502**, the client's text as the
     message (`HTTP 503: …`, `no answer`). It failed; asking again may work, so RabbitMQ retries it.
   - **its 4xx, 404 included: 500** (`another service refused our call: HTTP 409: …`, logged, never
     sent). We sent something it refuses, or asked for something that had to exist: our bug, a wrong key,
     two versions out of step. Asking again gets the same answer, so RabbitMQ nacks it for good. A request
     the client refused to send (its validator, status 400) is the same.
   So 503 always says *our storage* failed and 502 *a service we depend on* failed.
3. **Our own function's failure passes on unchanged.** A `ServiceResult` that failed, or a step's
   refusal (`std::optional<ServiceError>`), keeps the status, code and message its function chose.
4. **The number in `OR_<status>` is only ever the answer for "no value".** No value means an empty
   optional (`getLatestRowLocked`, `getPsp`), an empty array (`getHintsOf`), or another service's `null`
   (`json::optional<Model>`) or `[]`; never its 404, a path nothing answers. A read that gives a plain
   value (`appendRow`, `countHeartbeat`) always has one, so `OR_<status>` on it is just `TRY`.
5. **The line declares its variable**, `const auto`, named after the getter it calls
   (`allPlayerRows = …getAllPlayerRows(…)`; `cpp-code.md`, "Names"). `auto` is allowed here because the
   type comes from the macro (`cpp-code.md`, "Readable at first sight").
6. **The message, and the code before it, are built only when the line fails.** A message that
   concatenates strings costs nothing on the success path.

## What each kind of call gives

A storage read answers one of three shapes. That shape decides which macro you want:

| The storage answers | `TRY(call)` gives | `OR_<status>(call, …)` gives | Its "no value" |
| --- | --- | --- | --- |
| `StorageResult<T>` (a row that is always there, a counter, an appended row) | `T` | `T` (never fires the status) | none |
| `StorageResult<std::optional<T>>` (a row that may not exist) | `std::optional<T>` | `T` | `std::nullopt` |
| `StorageResult<std::vector<T>>` (rows) | `std::vector<T>`, perhaps empty | `std::vector<T>`, never empty | an empty array |
| `StorageResult<void>` (a write, a lock, COMMIT) | nothing: `TRY(write);` | (no value to check) | none |

Our own code answers `ServiceResult<T>` (the same three shapes, plus `ServiceResult<void>`) or a step's
refusal, `std::optional<ServiceError>`. `TRY` passes their failure on, and `OR_<status>` checks their
value the same way.

A boxpp service's generated client answers `boxpp::ServiceClientResult<T>` (a body),
`ServiceClientResult<std::optional<T>>` (a `json::optional<Model>`: the model or `null`),
`ServiceClientResult<std::vector<T>>` (a list) or `boxpp::ServiceClientVoidResult` (no body), the same
three shapes as the storage:

| The client answers | `TRY(call)` gives | `OR_<status>(call, …)` gives | Its "no value" |
| --- | --- | --- | --- |
| `ServiceClientResult<T>` | `T` (a copy of the client's answer) | `T` (never fires the status) | none |
| `ServiceClientResult<std::optional<T>>` | `std::optional<T>` | `T` | the service answered `null` |
| `ServiceClientResult<std::vector<T>>` | `std::vector<T>`, perhaps empty | `std::vector<T>`, never empty | the service answered `[]` |
| `ServiceClientVoidResult` | nothing: `TRY(call);` | (no value to check) | none |

A 404 is never "no value": the router, the load balancer and the ingress answer 404 for a path they don't
know (an older version without the endpoint, a wrong base URL), so it is a failed call (500). A read that
may find nothing answers `200: json::optional<Model>` instead, and the caller decides.

A third party's client (a spec with `third_party: true`: the payment providers, the exchange-rate API)
answers `boxpp::ClientResult<T>`, which the macros don't take: its rules are still to decide, so a call to
one keeps its `if`.

## Examples from the services

Every example below is in the code as written.

### A read whose empty answer is a normal answer: `TRY`

A player with no transactions gets an empty page, not an error
(`examples/billing_service/src/service/Transactions.cpp:31`):

```cpp
const auto allPlayerRows = TRY(getStorage().getAllPlayerRows(player));

return boxpp::ServiceResult<TransactionPage>::of(
  getTransactionPage(allPlayerRows, search, *from.value, *to.value, getSettings().transactionsHistoryMaxCount()));
```

A failed read answers 503. Otherwise `allPlayerRows` is the `std::vector<PaymentTransactionData>`, perhaps
empty. The ledger reads a player's balances the same way
(`examples/ledger_service/src/service/PlayerBalances.cpp:26`):

```cpp
const auto balances = TRY(getEngine().getBalances(ledger::OwnerType::Player, *owner));
```

### A row that may be missing, and that is fine: `TRY` keeps the optional

The deposit link may not exist yet. The code below decides what that means, so the optional travels on
(`examples/billing_service/src/psps/fourbill/FourBillDepositWebhook.cpp:224`):

```cpp
const auto link = TRY(billing.getStorage().getLatestRowOfType(transactionUuid, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider));

if (const std::optional<boxpp::ServiceError> refusedLatestRow = getRefusedLatestRow(*latestRowOf.value, link, transactionUuid))
{
  return refusedLatestRow;
}
```

`link` is a `std::optional<PaymentTransactionData>`. That is right whenever "not there" is a decision of
the pure function and not an error of the line.

### A row that must exist for the request: `OR_404`

**A read answers `null`; a command on a missing record answers 404** (`.claude/rules/spec-dialect.md`,
"Decided"). An HTTP endpoint that only gives back what is stored answers `200: json::optional<Model>`, and
its operation keeps the optional (`TRY`, or `ServiceResult<std::optional<T>>::of(storage call)`): the demo's
`GET /notes/{public_id}` (`GetNoteLookup.cpp`), the ledger's `GET /entries/{journal_entry_id}`, billing's
`GET /transactions/{uuid}` and its receipt id. `OR_404` is for an operation that can't go on without the
record the request names: a command (approve, cancel, set), or a read over a transport with no `null` to
answer. The demo's WebSocket and Telegram note reads are such
(`examples/demo_service/src/service/FindNote.cpp:7`):

```cpp
const auto note = OR_404(storage_.getNote(publicId), "NOTE_NOT_FOUND", "no note with public id " + publicId.value());
return boxpp::ServiceResult<Note>::of(note);
```

- The read failed: 503.
- No such note: 404, code `NOTE_NOT_FOUND`, the message.
- Otherwise `note` is the `NoteData`, not an optional.

A record our own data points at (a payment's player, the row just written) that isn't there is `OR_500`,
never `OR_404`: the caller didn't name it, so its absence is our bug (below).

### Today's API answers 400 for "not found": `OR_400` with the service's code

Billing keeps the statuses its clients already get. A webhook for a payment that doesn't exist answers
400 with billing's error code (`examples/billing_service/src/psps/payplay/PayplayWebhooks.cpp:230`):

```cpp
const auto latestRowLocked =
  OR_400(tx.getLatestRowLocked(uuid), billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuid.toString());

const PaymentTransactionData& previous = latestRowLocked;
```

The code is a generated enum. The macro writes it as its name (`DepositNoTransactionUuid`) through the
enum's `toStringStd`, so the file includes `generated/cpp/enums/DepositErrorCodeConversions.hpp`. A code
can also be plain text, as the demo's `"NOTE_NOT_FOUND"` is.

### A row that must exist because we just wrote it, or another row points at it: `OR_500`

After the provider approved the deposit, its latest row must be there. If it isn't, that's a bug, not the
caller's mistake (`examples/billing_service/src/service/ApproveDepositByPrm.cpp:49`):

```cpp
const auto latestRow = OR_500(tx.getLatestRow(transactionUuid), "deposit " + transactionUuid.value() + " has no row after its approval");
```

The same holds for the provider's own configuration row
(`examples/billing_service/src/psps/interkassa/InterkassaIntegration.cpp:164`). Before:

```cpp
const boxpp::StorageResult<std::optional<PspData>> psp = billing.getStorage().getPsp(billing_api::PspId::InterKassa);
if (!psp.ok())
{
  return boxpp::ServiceResult<std::int64_t>::ofError(boxpp::errorOf(psp));
}

if (!psp.value->has_value())
{
  return boxpp::ServiceResult<std::int64_t>::ofError(preparationFailed("no psp row for InterKassa"));
}

return boxpp::ServiceResult<std::int64_t>::of(money::getPspFee(**psp.value, cents, true, true));
```

After:

```cpp
const auto psp =
  OR_500(billing.getStorage().getPsp(billing_api::PspId::InterKassa), billing_api::DepositErrorCode::DepositPreparationFailed, "no psp row for InterKassa");

return boxpp::ServiceResult<std::int64_t>::of(money::getPspFee(psp, cents, true, true));
```

### An array that must not be empty: `OR_<status>` on rows

A payment provider with no currency hints can't price a deposit
(`examples/billing_service/src/psps/payplace/PayplaceGateway.cpp:191`):

```cpp
const auto hintsOf =
  OR_500(tx.getHintsOf(psp_), billing_api::DepositErrorCode::DepositPreparationFailed, "failed to determine payment provider currencies");
```

- The read failed: 503.
- No hints: 500, `DepositPreparationFailed`.
- Otherwise `hintsOf` is the `std::vector<PspHintsData>`, with at least one element.

### No value, or the wrong one: `OR_<status>` for the first, an `if` for the second

A withdrawal names a saved payment method. It must exist, and it must be this player's
(`examples/billing_service/src/service/RequestWithdrawal.cpp:156`):

```cpp
const billing_api::WithdrawalErrorCode code = billing_api::WithdrawalErrorCode::WithdrawalInvalidPaymentMethodId;
const auto paymentMethod = OR_400(storage.getPaymentMethod(paymentMethodId), code, "payment method not found for this player");

if (paymentMethod.playerId() != player)
{
  return boxpp::ServiceResult<std::optional<std::string>>::ofError(billing::badRequest(code, "payment method not found for this player"));
}
```

The macro takes the "missing" half. The rest of the check stays the `if` it was, now on the row itself
(`paymentMethod.playerId()`, not `paymentMethod->playerId()`).

### A write: `TRY(write);`

A write gives no value. The line is a statement
(`examples/billing_service/src/service/RequestDeposit.cpp:299`):

```cpp
TRY(tx.lockPlayerDeposits(player));
```

A write that gives its row back is a read as well. Here `stored` is the appended row, with its id
(`examples/billing_service/src/billing/payments/Recorder.cpp:15`):

```cpp
const auto stored = TRY(tx.appendRow(row));
```

### A check whose value is not used: `OR_<status>(…);`

The withdrawal only needs the provider to have currencies. Nothing below reads them, so the line declares
nothing (`examples/billing_service/src/psps/interkassa/InterkassaIntegration.cpp:430`):

```cpp
OR_500(getPspCurrencies(tx), billing_api::DepositErrorCode::FundsInvalidCurrency, "failed to determine payment provider currencies");
```

`getPspCurrencies` is our own function (a `ServiceResult<std::vector<billing_api::Currency>>`). Its
failure passes on as it is, and an empty list answers 500.

### Inside a transaction: the macro's `return` rolls it back

`getStorage().write<T>(work)` commits when `work` answers a value, and rolls back when it answers an
error. A macro's `return` is that error, so any failed line undoes everything the work did before it
(`examples/billing_service/src/service/UpdatePsp.cpp:17`):

```cpp
return getStorage().write<PspRef>(
  [&update](billing::BillingTx& tx) -> boxpp::ServiceResult<PspRef>
  {
    const auto psp = TRY(tx.getPsp(update.id()));

    const auto hintsOf = TRY(tx.getHintsOf(update.id()));

    TRY(updatePspRefusal(psp, hintsOf));

    TRY(tx.updatePsp(update));

    // TODO(billing): review — changed from today: today the answer is the new row's new id (bug
    // B12); here the id stays the provider's.
    return boxpp::ServiceResult<PspRef>::of(getPspRef(update.id()));
  });
```

The lambda states its return type (`-> boxpp::ServiceResult<PspRef>`). It must: the macro returns a
`boxpp::Failure`, and a lambda without a declared type can't deduce one type from two kinds of `return`.

### A read through our own transaction: `ServiceResult` arrays

A read the storage runs in its own transaction answers a `ServiceResult`. `OR_<status>` reads it like a
storage result (`examples/billing_service/src/psps/interkassa/InterkassaIntegration.cpp:144`):

```cpp
const auto currencies = OR_500(billing.getStorage().read<std::vector<billing_api::Currency>>(
                                 [](BillingTx& tx)
                                 {
                                   return getPspCurrencies(tx);
                                 }),
                               billing_api::DepositErrorCode::DepositPreparationFailed,
                               "failed to determine payment provider currencies");
```

### Our own results and steps: `TRY` passes the failure on as it is

The same `TRY` reads our own functions. A provider's answer, a player's profile or a payout request is a
`ServiceResult<T>`, and a step that can only refuse answers a `std::optional<ServiceError>`. Their
failure already carries the status its function chose, so `TRY` hands it on unchanged. Here is the PRM
approval of a deposit, whole (`examples/billing_service/src/service/ApproveDepositByPrm.cpp:33`):

```cpp
const boxpp::ServiceResult<PspAnswer> approved = getStorage().write<PspAnswer>(
  [this, &transactionUuid, &approvalComment](billing::BillingTx& tx) -> boxpp::ServiceResult<PspAnswer>
  {
    const auto latestRowLocked = TRY(tx.getLatestRowLocked(transactionUuid));          // storage: 503

    TRY(getPrmApprovalRefusal(transactionUuid, latestRowLocked));                       // a step's refusal, as it is

    const billing_api::PspId pspId             = latestRowLocked->pspId();
    billing::PspIntegration* const integration = getIntegration(pspId);
    if (!integration)
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(billing::badRequest("can't handle payment provider: " + billing_api::toStringStd(pspId)));
    }

    const auto answer = TRY(integration->approveDepositByPrm(tx, transactionUuid, approvalComment));   // the provider's status

    const auto latestRow = OR_500(tx.getLatestRow(transactionUuid), "deposit " + transactionUuid.value() + " has no row after its approval");

    TRY(announceDepositApproval(tx, getSettings(), pspId, latestRow, answer));          // a step's refusal

    return boxpp::ServiceResult<PspAnswer>::of(answer);
  });
```

Before, each of these four calls was its own block: `if (!answer.ok()) { return answer; }`,
`if (const std::optional<ServiceError> refused = …) { return ServiceResult<PspAnswer>::ofError(*refused); }`.
What is left is the operation: lock, check, approve, re-read, announce, answer. `answer` is the
`PspAnswer` itself, so the end wraps it again (`ServiceResult<PspAnswer>::of(answer)`).

A step that writes an event, for example, is one line wherever it is called
(`examples/billing_service/src/service/ApproveDepositByPrm.cpp:108`):

```cpp
TRY(billing::events::balanceUpdated(tx, settings, event));
```

`TRY` is right only when the failure goes on **as it is**. A check that changes it on the way stays an
`if`, because the change is a decision: `rolledBack(…)`, `readFailure(…)`, `conversionFailed(…)`,
`preparationFailed(…)`, `Settled::ofError(…)` or a new message around the callee's. (Billing's old
`as400Or503` and the other folds, which turned every failure into the few statuses an endpoint declared, are
gone: the spec declares every status service-wide and each failure answers its own.)

### A call to another of our services: `TRY` and `OR_<status>` read it like storage

The demo's `GET /notes/{public_id}`, `200: json::optional<Note>`
(`examples/demo_service/src/triggers/HttpAdminGetNotesPublicId.cpp`), answers the note or `null`. A
service calling it reads the answer as it reads its own storage:

```cpp
const auto note = TRY(demoAdmin_.getNote({.publicId = publicId}, requestId));                              // std::optional<Note>
const auto note = OR_404(demoAdmin_.getNote({.publicId = publicId}, requestId), "no note " + publicId.value());  // Note
```

- The demo answered 5xx, or didn't answer: 502, with the client's text.
- The demo answered 4xx (a wrong key, a path it doesn't have): 500.
- `null`: `TRY` gives an empty optional, `OR_404` answers 404 with its message.

Billing reads the ledger and account_service this way, straight through their generated clients, with
no wrapper between (`examples/billing_service/src/service/RequestWithdrawal.cpp:62`):

```cpp
const auto playerBalances                 = TRY(getLedgerPublic().getPlayerBalances({.playerId = player}));
const billing_api::Cents availableBalance = billing::money::getAvailableBalance(playerBalances, moneyConfig);

const auto profile = OR_404(getAccountService().getBillingProfile({.playerId = player}), "player " + std::to_string(player.value()) + " not found");
```

- The ledger or account_service failing: 502. Either refusing the call: 500.
- account_service's profile is `json::optional<BillingPlayerProfile>` (`clients/AccountServiceApi.yaml`):
  `null`, no such player, answers 404.
- Picking the available balance out of the ledger's accounts is a pure function
  (`logic/money/AvailableBalance`), so the line before it stays one `TRY`.

## What the client gets

The macro returns a `boxpp::ServiceError`. The operation's `ServiceResult` carries it to its trigger, and
the transport answers it (`service-runtime.md`, "Handlers"):

| Line | HTTP status | JSON body |
| --- | --- | --- |
| a failed storage call | 503 | `{"error": "<the storage's message>", "code": "Retryable"}` (its error type) |
| a call to another of our services that failed | 502 | `{"error": "HTTP 503: <its message>"}` (the client's text) |
| a call to another of our services that it refused (4xx) | 500 | boxpp's `{"error": "Internal server error"}`; the message is logged, never sent |
| `OR_404(…, "NOTE_NOT_FOUND", "no note …")`, nothing there | 404 | `{"error": "no note …", "code": "NOTE_NOT_FOUND"}` |
| `OR_500(…, "deposit … has no row after its approval")` | 500 | boxpp's `{"error": "Internal server error"}`; the message is logged, never sent |

**The endpoint's spec must declare the status** (`503: json::Error`, `404: json::Error`). A status it
doesn't declare becomes boxpp's 500, with the error logged. A WebSocket reply carries the status as its
error code. RabbitMQ retries a 503 (Unavailable, our storage) and a 502 (BadGateway, a service we depend
on), and nacks the rest for good (`RmqResult::ofError`), a 500 for another service's refusal among them. A chron job logs it.

## Where the macros don't fit (yet)

Leave the code as it is when:
- **A storage failure must answer something other than 503**, because the API already answers it that
  way. MonoFop's and GumBallPay's `getHintsOf`, for example, answer a failed read with 500
  `DepositPreparationFailed`. `TRY` would change that to 503: an API change, made on its own.
- **An empty answer is a normal answer with its own reply.** `WithdrawalLimits` answers "no deposits" as
  a verdict, not as an error. Use `TRY`, then decide.
- **The function returns something else.** The macros return into a `ServiceResult<T>` or a
  `std::optional<ServiceError>`. A provider webhook's `Settled`, a `bool`, a text, a ledger receipt or a
  bare `boxpp::ServiceError` (billing's `conversionFailed` helpers) can't take a `boxpp::Failure`.
- **The failure changes on the way:** `rolledBack(…)`, a new message. That is a
  decision about the status, and it stays an `if` (above).
- **The line only logs** and carries on (a poller that skips one payment).

Refusals (`if (cond) { return error; }`) are plain `if`s for now.

## How it works

`TRY` expands to a GCC/Clang **statement expression**, `({ … })`. Its last expression is its value, and a
`return` inside it returns from the enclosing function:

```cpp
#define TRY(expr)                                                                  \
  ({                                                                               \
    auto boxppResult = (expr);                                                     \
    if (!boxpp::detail::gotThrough(boxppResult))                                   \
    {                                                                              \
      return boxpp::Failure{boxpp::detail::callFailure(boxppResult)};              \
    }                                                                              \
    boxpp::detail::valueOfCall(std::move(boxppResult));                            \
  })
```

`OR_<status>` adds one step after `gotThrough`: `hasValue` (an optional's `has_value()`, an array's
`!empty()`, `true` for anything else). Then it gives `valueInside` instead of `valueOfCall`. Each of these
functions is a plain overload per result shape: `StorageResult<T>`, `ServiceResult<T>`, a step's
`std::optional<ServiceError>`, `std::optional<T>` and `std::vector<T>` inside them, `void`.

`boxpp::Failure` (`Failure.hpp`) holds the error. It converts to the enclosing function's
`ServiceResult<T>` (`ofError`) or `std::optional<ServiceError>` (the error itself). That is the
`std::unexpected` pattern: one return type that becomes whichever result the function answers.

What follows from it:
- **GCC and Clang only.** MSVC has no statement expressions. boxpp builds with GCC (Docker) and Clang
  (macOS), without `-Wpedantic`.
- **Pistache's `TRY` gives way.** `<pistache/common.h>` defines a `TRY` of its own, and a service's files
  read it first, through the runtime's precompiled headers. `ResultMacros.hpp` undefines it, the
  `#undef min` after `<windows.h>` pattern. Pistache uses it only in its own headers, which are read by
  then. A Pistache header read after `ResultMacros.hpp` fails the build ("TRY" redefined) instead of
  silently taking either.

## Where this comes from

| Language or library | The same idea |
| --- | --- |
| SerenityOS / Ladybird (C++) | `auto file = TRY(Core::File::open(path));`, the same statement expression and the same name |
| Boost.Outcome (C++) | `BOOST_OUTCOME_TRYX(expr)`, the expression form |
| Abseil, Chromium, TensorFlow, Arrow (C++) | `ASSIGN_OR_RETURN(auto x, expr)`, `RETURN_IF_ERROR(expr)`: the standard-C++ form, one macro per shape |
| Rust | `let x = call()?;`, the same operator |
| Zig | `const x = try call();` and its error return trace |
| Swift | `let x = try call()` |
