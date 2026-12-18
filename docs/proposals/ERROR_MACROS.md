# One line per failure, its status written there (proposal)

Status: **proposed** (2026-12-17). The decisions below were taken in a discussion with the owner. The
"Open points" at the end still need answers. Nothing is implemented yet.

## The problem

An operation reads from its storage, calls a provider or another service, maybe validates, and then
runs a pure function on what it got. Every one of those calls costs about five lines (declare the
result, `if (!x.ok())`, braces, a `return` that converts the error), and the `return` stacks
converters. From billing's `Transactions.cpp`:

```cpp
const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = storage().allPlayerRows(player);
if (!rows.ok())
{
  return boxpp::ServiceResult<TransactionPage>::ofError(as400Or503(boxpp::asServiceError(boxpp::errorOf(rows))));
}
//      4. wrap it, spelling T                       3. the endpoint's status  2. storage → service  1. take the error out
```

Measured in billing (`refactor/billing-steps-private-static`, 148664d2, 26.7k lines of `.cpp`/`.tpp`):

| What | Count |
| --- | --- |
| `if (!x.ok())` checks | 469 (≈ 2,300 lines, ~9% of the code) |
| `ofError(…)` | 757 |
| `asServiceError(boxpp::errorOf(…))` | 55 |
| Folding helpers: `as400Or503`, `as400Or502Or503`, `as404Or503`, `as503`, `as400`, `answered(result, fold)` | 39 calls of `as400Or503` alone |
| Result shapes in use | `ServiceResult<T>`, `StorageResult<T>`, `std::optional<ServiceError>` (as a status, 362), `ClientResult<T>`, `CreateResult<T>`, `ServiceResult<std::optional<ServiceError>>` (commit, then fail) |

Steps 1, 2 and 4 are mechanical. Step 3 hides the status: `as400Or503` answers NotFound, Conflict and
BadGateway as 400, and Internal as 503, because the endpoint's spec declares only 400 and 503. A reader
can't tell from the call site what the client gets.

## Decided (the owner, 2026-12-17)

1. **The status is written where the failure is decided.** No folding helpers: 404 is 404, not 400.
2. **Macros are fine.** AI writes the operations and people review them, so the code must read in
   a few lines: fetch, fetch, fetch, then the pure function.
3. **The status is in the macro's name**: `RETURN_400_IF(cond, message)`. That makes more macros, all
   sharing one implementation, but every line says what it answers.
4. **A storage failure is always 503**, for reads and writes alike, including a lost commit. The
   storage error's type is still logged.
5. **A missing row is 404**, or **500** when the row must exist (we just wrote it, or another row
   points at it). Its absence is then a bug, not the caller's mistake.
6. **The macro declares the variable.** You write only a name, and the macro writes `const auto`.

## Decided (the owner, 2026-12-18)

7. **`TRY` means "the call must get through", and nothing else.** A storage call that failed answers
   503; our own function's failure (a `ServiceResult`, a step's refusal) passes on with the status it
   chose. The value is as it was given: an optional stays optional, a write gives nothing (`TRY(write);`).
8. **`OR_<status>` is `TRY` and then a value.** The number is only ever what the line answers when the
   call got through and gave nothing. There is no `OR_503`: it read as "503 when empty" while it never
   checked for a value. `OR_RETURN`, `RETURN_IF_FAILED` and `RETURN_503_IF_FAILED` are `TRY` too.
   A storage read answers an optional or an array, so "no value" is an empty optional **or an empty
   array**: `const auto hintsOf = OR_500(tx.getHintsOf(psp), "…")`. `TRY` keeps an empty array as it is.
9. **Pistache's `TRY` gives way.** `<pistache/common.h>` defines a `TRY` for its socket calls, and a
   service's files read it first, through the runtime's precompiled headers. `ResultMacros.hpp`
   undefines it, the `#undef min` after `<windows.h>` pattern: Pistache uses it only in its own headers,
   read by then, and a Pistache header read later fails the build ("TRY" redefined) instead of
   silently taking either.
10. **A call to another service that didn't get through answers 502.** No answer, a status other than
    its 2xx, or a body that didn't read: `TRY(client.getX(…))` answers 502 with the client's text. 503
    then always says *our storage* failed, and 502 *a service we depend on*. (Refined by 13: another
    service's 4xx answers 500. Its 404 is no longer "no value": 14.)
11. **RabbitMQ retries a 502 as well as a 503.** A consumer whose dependency failed requeues the message
    (`RmqResult::ofError`) instead of dropping it.

## Decided (the owner, 2026-12-18): the contract between our services

boxpp is the base for 30+ services built from scratch, so the contract between them is ours to
choose. Third-party APIs (the payment providers, the exchange-rate API) are left for later (17).

12. **One status per cause, the same in every boxpp service:**

    | What happened | Status |
    | --- | --- |
    | The request fails validation and never reaches the trigger | 400 |
    | Authorization failed: the key or token the endpoint's `auth:` asks for is missing or wrong | 401 |
    | The record the request names isn't there, or the path matches no route | 404 |
    | A valid request the current state refuses | 409 |
    | Our storage failed | 503 |
    | A service we depend on failed | 502 |
    | What we didn't expect: an exception, a broken invariant, another service refusing what we sent (13) | 500 |

13. **How a boxpp service reads another one's answer**, through its generated client and `TRY` /
    `OR_<status>`:

    | Its answer | For the caller |
    | --- | --- |
    | 2xx with a value | the value |
    | 2xx with an empty value (`null`, `[]`) | no value: `TRY` passes it on, `OR_<status>` answers its status, exactly as on a storage read |
    | any 4xx, 404 included | **500**: we sent something it refuses, or asked for something that had to exist. Our bug, a wrong key, or two versions out of step. Asking again gets the same answer, so RabbitMQ nacks it for good |
    | 5xx, no answer, a body that doesn't read | **502**: it failed. Asking again may work, so RabbitMQ requeues it (11) |

    The caller doesn't care which 4xx it was: one bucket. Splitting by "would asking again help"
    keeps a consumer from requeueing a refused message forever (boxpp has no dead-letter queue).
    This is Google's rule (API design guide, "Errors", on propagating them): a dependency's error
    is re-attributed, not passed through, and a server that gets `INVALID_ARGUMENT` from a backend
    answers `INTERNAL` itself. 502 for the rest is the gateways' convention (Envoy, nginx, AWS ALB:
    the upstream failed).

14. **Between services, 404 is never "no value".** HTTP has no status that tells "no such record"
    from "no such route" (RFC 9110: nothing at this URL), and our router, the load balancer and the
    ingress all answer 404 for a path they don't know: a version that lacks the endpoint, a wrong
    base URL. Read as "missing", that fails silently. So a read that may legitimately find nothing
    answers **200 with an empty value**, and the caller decides with the macros whether that's an
    error, as it does for storage. This is the repository pattern: Spring Data's `findById` returns
    `Optional<T>` and the caller writes `.orElseThrow()`; `OR_404` is our `orElseThrow`. Our
    services still answer 404 to a browser or the frontend (`OR_404` in an operation). This
    replaces the 404 half of 10.

15. **A single record that may be missing is `json::optional<Model>`**, a spec dialect addition (below;
    its details need the owner's yes). A list needs nothing new: `json::array<Model>` answers `[]`.

16. **The macros take the clients of our own services only.** Their result is its own type, so a
    call to a third party doesn't compile with `TRY` until its rules are decided (17). Its name and
    how the generator tells the two apart are open (open point 10).

17. **Third-party APIs come later.** Until then a call to one keeps its explicit `if`.

## A record that may be missing: `json::optional<Model>` (proposed)

```yaml
http/private/get/player/profile:
  query: PlayerRef
  responses:
    200: json::optional<PlayerProfile>   # null: no such player
```

- **On the wire** the body is the model's JSON or `null`, with status 200. The endpoint keeps exactly
  one 2xx, so no 204 beside the 200.
- **The handler** answers `Result::ok(profile)` or `Result::ok(std::nullopt)`, or
  `Result::of(result)` for a `ServiceResult<std::optional<PlayerProfile>>`. An operation that reads
  the storage's optional passes it on as it is.
- **The generated C++ client** returns an optional value, which the macros read like a storage read:

  ```cpp
  const auto profile = TRY(accountService_.getProfile(player));  // std::optional<PlayerProfile>
  const auto profile = OR_404(accountService_.getProfile(player), "no player " + …);  // PlayerProfile
  ```

- **The TypeScript client** types it `PlayerProfile | null`.
- Only a 2xx may be `json::optional<…>`.

## How other languages do it

| Language | Form | Conversion |
| --- | --- | --- |
| Go | `if err != nil { return fmt.Errorf("ctx: %w", err) }`, 3 lines per call. The Go team stopped pursuing new syntax for it in 2025. | by hand |
| Rust | `let row = tx.latest_row(id)?;`, and `.ok_or(NotFound(…))?` for "missing" | `From<StorageError> for ServiceError`, once |
| Zig | `const row = try latestRow(id);` | error sets merge |
| Haskell, Scala, Kotlin (Arrow) | `do`, `for`, `either { f().bind() }` | `mapLeft` |
| C++23 `std::expected` | `.and_then(…).transform_error(…)` | lambdas, which nest when a later step needs earlier values |
| **C++: Abseil, Chromium, TensorFlow, Apache Arrow** | **`ASSIGN_OR_RETURN(auto x, expr)`, `RETURN_IF_ERROR(expr)`**. Chromium's `base/types/expected_macros.h` adds an optional error transform. | per call |
| C++: SerenityOS / Ladybird | `auto x = TRY(expr);` | a GCC/Clang statement expression, not standard C++ |

**This proposal follows the Abseil/Chromium macros**, the established C++ form. Our own additions are
the status in the name, one rule for a call that didn't get through (always 503) and the compile-time rule below. They are
flagged as ours.

## The macros

`<status>` is one of boxpp's six error statuses: 400, 404, 409, 500, 502, 503. There is one macro per
status and form, each a one-line `#define` over a shared implementation.

| Macro | Does |
| --- | --- |
| `RETURN_<status>_IF(cond, [code,] message)` | refuse with that status |
| `ASSIGN_OR_<status>(name, expr, [[code,] message])` | `const auto name` = the value (an optional's value, a checked pointer); no value → that status; a call that didn't get through → 503 |
| `RETURN_<status>_IF_FAILED(expr)` | a call with no value; a failure answers that status |
| `ASSIGN_OR_RETURN(name, expr)` | our own function's result; its status and message pass through unchanged |
| `RETURN_IF_FAILED(expr)` | our own call with no value, passed through |

**One rule for calls that didn't get through: they always answer 503** (decided 2026-12-17 for storage, 2026-12-18 for every call),
whatever the macro's number. That covers storage that fails, our own service down or answering 5xx, and a provider that can't be reached.
**The number is what the line answers when the call got through but gave no value:** no row (an empty
optional), the called service's 404, a provider's refusal, a null pointer, a validator's refusal. So one
macro covers a find (`OR_404`: read failed → 503, no row → 404) and a row that must exist (`OR_500`).

**The rule (ours): a number in the name sets the status; no number passes the callee's error through.**
Storage, client and validator results carry no HTTP status, so a numberless macro refuses them at
compile time (`static_assert`). This forces the status to be written where the failure is born, and
the compiler checks rule 1.

`code` is optional: today's `DepositErrorCode` / `WithdrawalErrorCode` (209 of billing's ~450 errors
carry one), answered as the Error body's `code`.

## The expression form (the owner's preference, 2026-12-18)

The owner prefers the value to come out of the macro, so the line reads like an ordinary
initialisation and follows the variable-naming rule (`cpp-code.md`, "Names": a variable takes the name
of the getter it is initialised from):

```cpp
const auto latestRowLocked = OR_404(tx.getLatestRowLocked(transactionUuid), "transaction not found by uuid: " + transactionUuid.value());
const auto allPlayerRows   = TRY(getStorage().getAllPlayerRows(player));
const auto answer          = TRY(integration->approveDepositByPrm(tx, transactionUuid, approvalComment));   // the callee's status
RETURN_400_IF(!prmApproves(latestRowLocked.pspId()), "payment provider does not support deposit approval");
```

Standard C++ can't do this: a `return` is a statement, and an initialiser must be an expression.
GCC and Clang can, with a **statement expression**, `({ … })`. The block's last expression is its value,
and a `return` inside it returns from the enclosing function:

```cpp
#define OR_404(expr, message)                                                        \
  ({                                                                                 \
    auto boxppFound = (expr);                                                        \
    if (!boxppFound) { return boxpp::Failure{boxpp::statusError<503>(boxppFound)}; } \
    if (!*boxppFound) { return boxpp::Failure{boxpp::statusError<404>(message)}; }   \
    *std::move(*boxppFound);                                                         \
  })
```

That is its expansion for a read that may find nothing (`Result<std::optional<T>>`). The real macro is
one line over an overload per shape, `boxpp::orStatus<404>(…)`: a read with a value, a client call, a
pointer, an optional, a validator's result.

This is a well-known pattern:
- SerenityOS / Ladybird write every fallible call as `auto file = TRY(Core::File::open(path));`.
- Boost.Outcome offers it as `BOOST_OUTCOME_TRYX` beside the standard `BOOST_OUTCOME_TRY(var, expr)`.
- The Linux kernel's macros are built on statement expressions.

| Macro (expression form) | Gives | Failure |
| --- | --- | --- |
| `OR_<status>(expr)` | the value | no value → that status, the callee's message; didn't get through → 503 |
| `OR_<status>(expr, [code,] message)` | the value, the optional's value or the checked pointer | no value → that status, `message: <the callee's message>` (the message alone for a pointer or an optional); didn't get through → 503 |
| `TRY(expr)` | the value as it was given (an optional stays optional; nothing for a write) | didn't get through → 503 for a storage call; our own function's failure with its status and message |

The statement macros: `RETURN_<status>_IF(cond, [code,] message)`, `RETURN_<status>_IF_FAILED(expr)`
(not built yet) and `TRY(expr);` for a call with no value.

What it costs, to decide with it:
- **boxpp is then GCC/Clang only.** MSVC has no statement expressions, and `-Wpedantic` warns about them
  (boxpp builds with GCC in Docker and Clang on the Mac, without `-Wpedantic`).
- **`auto` on these lines.** The type comes from the macro, so `cpp-code.md`'s "`auto` only where the
  type is written on the same line" gets an exception for them.
- **The value is moved out of a temporary** the macro owns, so it is a value, never a reference into it.

## Each shape

Every row is a real call site on `develop`, as it reads after the change (expression form), with
today's code beside it. Paths are under `examples/billing_service/src/`.

**Storage**

| Shape | Today | With the macros |
| --- | --- | --- |
| A read of a value or an array; an empty array is a normal answer (`service/Transactions.cpp:38`) | `getAllPlayerRows(player)`, then `if (!allPlayerRows.ok())` → `ofError(as400Or503(asServiceError(errorOf(…))))` | `const auto allPlayerRows = TRY(getStorage().getAllPlayerRows(player));` |
| A read that may find nothing, `Result<std::optional<T>>` (`service/RequestWithdrawal.cpp:190`) | `getPaymentMethod(id)`, `if (!paymentMethod.ok())`, then `if (!*paymentMethod.value …)` → 400 | `const auto paymentMethod = OR_404(storage.getPaymentMethod(paymentMethodId), code, "payment method not found for this player");` |
| The same, where the row must exist: we just wrote it (`service/ApproveDepositByPrm.cpp:59`) | `tx.getLatestRow(uuid)`, two `if`s, `internal("… has no row after its approval")` | `const auto latestRow = OR_500(tx.getLatestRow(transactionUuid), "deposit " + transactionUuid.value() + " has no row after its approval");` |
| A write with no value (`service/RequestDeposit.cpp:322`) | `if (const StorageResult<void> locked = tx.lockPlayerDeposits(player); !locked.ok())` → `ofError(asServiceError(errorOf(locked)))` | `TRY(tx.lockPlayerDeposits(player));` |
| A transaction: `getStorage().write<T>(lambda)` (`service/ApproveDepositByPrm.cpp:32`) | the lambda returns `ofError(…)` to roll back | inside the lambda, every macro's `return` rolls back; outside, `TRY(getStorage().write<PspAnswer>(…));` |

**Our own functions** (their errors already carry a status)

| Shape | Today | With the macros |
| --- | --- | --- |
| A function that records a row (`psps/payplay/PayplayWebhooks.cpp:303`) | `const ServiceResult<PaymentTransactionData> recorded = payments::record(…)`, `if (!recorded.ok()) return rolledBack(*recorded.error);` | `const auto recorded = TRY(payments::record(tx, billing.getSettings(), callbackRow));` |
| An operation step (`service/ApproveDepositByPrm.cpp:53`) | `if (!answer.ok()) return answer;` | `const auto answer = TRY(integration->approveDepositByPrm(tx, transactionUuid, approvalComment));` |
| A step that answers only a refusal, `std::optional<ServiceError>` (`service/ApproveDepositByPrm.cpp:41`) | `if (const std::optional<ServiceError> refused = getPrmApprovalRefusal(…)) return ofError(*refused);` | `TRY(getPrmApprovalRefusal(transactionUuid, latestRowLocked));` |
| A pointer that may be null (`service/ApproveDepositByPrm.cpp:47`) | `if (!integration) return ofError(badRequest("can't handle payment provider: …"));` | `const auto integration = OR_400(getIntegration(pspId), "can't handle payment provider: " + toStringStd(pspId));` (the checked pointer, used with `->`) |

**Refusals** (a condition, not a call)

| Shape | Today | With the macros |
| --- | --- | --- |
| A rule the request breaks, with today's error code (`service/RequestWithdrawal.cpp:203`) | `if (found.pspId() != request.pspId()) return ofError(badRequest(code, "…"));` | `RETURN_400_IF(paymentMethod.pspId() != request.pspId(), code, "payment method's provider does not match \"psp_id\"");` |
| Missing data the operation needs (`service/FinalizeApproval.cpp:28`) | `if (!profile.kyc()) return ofError(badRequest(WithdrawalInsufficientData, "missing KYC personal data …"));` | `RETURN_400_IF(!profile.kyc(), billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "missing KYC personal data for playerId: " + std::to_string(profile.playerId().value()));` |
| An empty result that is a business outcome, not an error (`service/WithdrawalLimits.cpp:167`) | `if (rows.value->empty()) return getVerdictOf(FailedDueToNoDeposits, …);` | stays a plain `if`: it answers a verdict, not a failure |

**Other services and providers**

| Shape | Today | With the macros |
| --- | --- | --- |
| Our own service, down (`billing/ledger/LedgerPort.cpp:17`) | `if (!playerBalances.ok() …) return ofError(unavailable("the ledger's balances: " + error));` | `const auto playerBalances = TRY(reads_.getPlayerBalances({.playerId = player}));` |
| Our own service, "no such thing" (`billing/players/PlayerDirectory.cpp:17`) | `if (billingProfile.statusCode == 404) → notFound(…)`, then `if (!billingProfile.ok() …) → unavailable("account_service: …")` | `const auto billingProfile = OR_404(client_.getBillingProfile({.playerId = player}), "player " + std::to_string(player.value()) + " not found");` (account_service down → 503, its 404 → 404) |
| A provider that answered wrong (`psps/payplace/PayplaceGateway.cpp:605`) | `if (!answered.ok() …) return ofError(badGateway("failed to create Payplace withdrawal transaction: " + error));` | `const auto createdPayout = OR_502(payout_->createPayoutInvoice({…}), "failed to create Payplace withdrawal transaction");` (the provider answered with an error → 502; unreachable → 503, where today answers 502) |
| A provider failure that is business logic (`psps/payplace/PayplaceGateway.cpp:360`: write a failure row, then answer) | `if (!answered.ok() …) return creationFailed(text, text);` | stays a plain `if`: the macros cover a bare return, not "do something, then return" |

**Models**

| Shape | Today | With the macros |
| --- | --- | --- |
| A model built from values its validator may refuse (`service/FinalizeApproval.cpp:40`) | `if (!made.model) return ofError(internal("the payout request breaks its model: " + error));` | `const auto withdrawalRequest = OR_500(WithdrawalRequestValidator::create(fields), "the payout request breaks its model");` |
| A model built only from valid parts (`service/BillingService.cpp`, `getPspRef`) | `billing::expectValid(PspRefValidator::create({.id = id}), "PspRef")` | unchanged: a refusal is a bug, `boxpp::fatal` |

**Commit, then fail** (`psps/payplay/PayplayWebhooks.cpp:310`, 5 in billing's webhooks): `return committed(internal(DepositCurrencyConversionFailed, errorJson));`
stays a named return. It is rare and deliberate. Every `rolledBack(*x.error)` around it (26) becomes a
macro, because a macro's return rolls back.

With a message, `OR_<status>(expr, message)` answers `message: <the callee's own message>`
("the ledger's balances: HTTP 503 …"). For a pointer or an optional, which carry no message, the
message is all there is.

## Before and after

Today's `BillingService::approveDepositByPrm` is 57 lines
([ApproveDepositByPrm.cpp](../../examples/billing_service/src/service/ApproveDepositByPrm.cpp)): five
`if (!x.ok())` blocks, each converting the error through `errorOf` → `asServiceError` → `ofError`,
and `as400Or503` folding the status at the end.

### With the expression form (the owner's preference)

```cpp
boxpp::ServiceResult<void> BillingService::approveDepositByPrm(const DepositApproveByPrm& approval) noexcept
{
  const boxpp::Uuid& transactionUuid = approval.transactionUuid();
  const std::string approvalComment  = getApprovalComment(approval);

  TRY(getStorage().write<PspAnswer>(
    [&](billing::BillingTx& tx) -> boxpp::ServiceResult<PspAnswer>
    {
      const auto latestRowLocked = OR_404(tx.getLatestRowLocked(transactionUuid), "transaction not found by uuid: " + transactionUuid.value());
      const billing_api::PspId pspId = latestRowLocked.pspId();
      RETURN_400_IF(!prmApproves(pspId), "payment provider does not support deposit approval: " + toStringStd(pspId));
      const auto integration = OR_400(getIntegration(pspId), "can't handle payment provider: " + toStringStd(pspId));
      const auto answer      = TRY(integration->approveDepositByPrm(tx, transactionUuid, approvalComment));
      const auto latestRow   = OR_500(tx.getLatestRow(transactionUuid), "deposit " + transactionUuid.value() + " has no row after its approval");
      TRY(announceDepositApproval(tx, getSettings(), pspId, latestRow, answer));
      return boxpp::ServiceResult<PspAnswer>::of(answer);
    }));

  return boxpp::ServiceResult<void>::of();
}
```

```cpp
boxpp::ServiceResult<TransactionPage> BillingService::getTransactions(const billing_api::PlayerId& playerId, const TransactionSearch& search) noexcept
{
  const auto fromSearchBound = OR_400(billing::transactions::getSearchBound(search.from(), false, std::nullopt));
  const auto toSearchBound   = OR_400(billing::transactions::getSearchBound(search.to(), true, std::nullopt));
  RETURN_400_IF_FAILED(billing::transactions::getTimeRangeRefusal(fromSearchBound, toSearchBound));
  logDroppedStatuses(search);
  const auto allPlayerRows = TRY(getStorage().getAllPlayerRows(playerId));
  return boxpp::ServiceResult<TransactionPage>::of(
    getTransactionPage(allPlayerRows, search, fromSearchBound, toSearchBound, getSettings().transactionsHistoryMaxCount()));
}
```

How each line reads:
- **The variable is named after the getter** (`latestRowLocked = …getLatestRowLocked(…)`), and the line
  says what happens when there is nothing to name: 404 or 500 (`OR_<status>`), or nothing to decide (`TRY`: 503 for a failed storage call, the callee's own status otherwise).
- **Every status is written where it is decided.** Nothing converts it afterwards.
- **What is left is the operation:** read, read, decide, write, answer.
- **When one getter is called twice in a function**, the names say which call is which
  (`fromSearchBound`, `toSearchBound`).

### The same in standard C++ (the name as the macro's argument)

If the expression form is turned down (it is GCC/Clang only), the macros take the variable's name and
declare it themselves (`const auto <name> = …`), as Abseil's and Chromium's do:

```cpp
ASSIGN_OR_404(latestRowLocked, tx.getLatestRowLocked(transactionUuid), "transaction not found by uuid: " + transactionUuid.value());
const billing_api::PspId pspId = latestRowLocked.pspId();
RETURN_400_IF(!prmApproves(pspId), "payment provider does not support deposit approval: " + toStringStd(pspId));
ASSIGN_OR_400(integration, getIntegration(pspId), "can't handle payment provider: " + toStringStd(pspId));
ASSIGN_OR_RETURN(answer, integration->approveDepositByPrm(tx, transactionUuid, approvalComment));
ASSIGN_OR_500(latestRow, tx.getLatestRow(transactionUuid), "deposit " + transactionUuid.value() + " has no row after its approval");
RETURN_503_IF_FAILED(announceDepositApproval(tx, getSettings(), pspId, latestRow, answer));
return boxpp::ServiceResult<PspAnswer>::of(answer);
```

## How it works

- **Every result reads like `std::expected`.** `ServiceResult`, `StorageResult`, `ClientResult`,
  `ClientVoidResult` and `CreateResult` get `explicit operator bool` and `operator*` / `operator->`, as
  `std::optional`, `std::expected` and smart pointers have them. A macro's body is then the same for
  every shape, pointers and optionals included: `if (!tmp) return …; const auto name = …;`.
- **`boxpp::failureOf(result)`** is one overload per shape, for the macros' use: the result's own
  message and code, as a ServiceError. It plays the role of Rust's `From`.
- **`boxpp::Failure{error}`** is what a macro returns. It converts to any `ServiceResult<T>` and to
  `std::optional<ServiceError>`, so a macro never spells `T`. This is the `std::unexpected` pattern.
- **The status is a template argument**: `boxpp::statusError<503>(message, code)`, with a
  `static_assert` that it is one of the six. `RETURN_530_IF` doesn't exist, and a hand-written
  `statusError<530>` doesn't compile.
- **The value is moved out**: `const auto name = *std::move(tmp);`, no copy. A pointer gives the
  pointer itself, because copying the object it points to could slice it or fail to compile.
- **The message is built only on failure**, because the macro evaluates its argument inside the `if`.
  A long `"…" + uuid.value()` costs nothing on the success path.
- **The hidden variable is unique** (`__COUNTER__`), so two macros can sit on adjacent lines.
- **No throw** (`.claude/rules/cpp-code.md`): a macro only returns. It works in any function or lambda
  that returns a result type.
- **A status the endpoint doesn't declare** is answered, as today, as boxpp's 500 with the failure
  logged (the generated `Result::ofError`). Writing real statuses means the spec declares them.

## Where the error was decided (proposed 2026-12-18)

The owner wants every error to name the exact line that decided it, so an issue is found from the
log in one step. boxpp has everything needed: C++20's `std::source_location`, a per-request uuid
(`debug_data.request_uuid`, already in every JSON response) and one place every failure passes,
the generated `Result::of`.

**1. The error carries its trace, not in its message.** `ServiceError` (service/spec/models/ServiceError.yaml)
gains a field:

```yaml
  trace: array<string> # where it was decided, then each place that passed it on: "service/ApproveDepositByPrm.cpp:31"
```

The message stays what the caller reads. File paths and line numbers say how the service is built, so
they don't go to callers by default (point 3).

**2. Every place that decides or passes an error adds its line.** The macros capture the line they
are written on: a macro is expanded where it's used, so `std::source_location::current()` inside it
is that line:
- `OR_404`, `RETURN_400_IF`, … and `TRY` over a failed storage call (they decide the status) start the
  trace with their own line;
- `TRY` over our own function's failure (it passes a callee's error on) appends its line.

So the trace reads from the line that decided the error up to the trigger. This is Zig's *error
return trace*, where every `try` a failure passes adds its address. Abseil's `StatusBuilder` records the
`SourceLocation` of `RETURN_IF_ERROR` the same way.

**3. Hand-written errors get it too.** Without a macro, the builders take the caller's line as a
defaulted argument, the standard C++20 idiom:

```cpp
ServiceError notFound(const std::string& message, const std::optional<std::string>& code = std::nullopt,
                      std::source_location where = std::source_location::current()) noexcept;
```

`return boxpp::Failure{boxpp::notFound("no note 7")};` records its own line with nothing added.
`storageError(type, message, where)` does the same, so a storage failure names the storage line that
failed, and `TRY` adds the service line that called it.

**4. Who sees it.**
- **The log, always.** The generated `Result::of` writes one line per failed request, with its
  request uuid:

  ```
  [billing] 404 POST /deposits/approve request 6f1c2b1a-…: transaction not found by uuid: 7b2e…
    at billing_service/src/service/ApproveDepositByPrm.cpp:31
    ← billing_service/src/triggers/HttpAdminPostDepositsApprove.cpp:9
  ```

  A caller reporting a problem quotes `debug_data.request_uuid` from the response. That finds the line,
  and the line names the code.
- **The response, only where a setting allows it.** `BaseSettings.expose_error_trace: optional<bool>`
  (default false) adds `debug_data.error_trace` to an error response, on local and staging.
  Production answers as today.

**5. Paths are the repository's, not the build machine's.** `__FILE__` and `std::source_location` give
the compiler's path (`/app/boxpp/examples/…`). CMake adds `-ffile-prefix-map=<source dir>/=` (GCC and
Clang, the reproducible-builds flag), so the trace reads `billing_service/src/service/…`, and the
binaries no longer depend on where they were built.

**What it costs:**
- **Nothing on success.** `source_location` is a few constants. The trace is built only when a
  failure is returned: one short string per frame, capped at 16 frames.
- **Line numbers belong to one commit,** so the log line also names the image's commit (the build
  passes `git rev-parse --short HEAD` as a define).
- **`ServiceError` gains a field,** a change to boxpp's contract. Its JSON (`json::Error`:
  `{"error", "code"}`) is unchanged unless the setting is on.
- **Without the macros** (the standard-C++ form), the same works: the location goes in as an argument
  either way.

## What it replaces

| Today | With this |
| --- | --- |
| `as400Or503`, `as400Or502Or503`, `as404Or503`, `as503`, `as400`, `answered(result, fold)`, `Fold` | the status in each macro's name |
| `ServiceResult<T>::ofError(boxpp::asServiceError(boxpp::errorOf(r)))` | `ASSIGN_OR_503` / `RETURN_503_IF_FAILED` |
| `rolledBack(e)` (26 in the webhooks) | any macro: its return rolls the transaction back |
| `readFailure`, `recordAlone`'s first check, the `if (!x.ok())` blocks | one line each |
| `StorageResultAccess.hpp` (`valueOf`, `errorOf`) in operations | `operator bool` / `operator*` |

## Consequences

- **API changes where billing answers 400 for "not found" today** (28 places): these endpoints add
  `404: json::Error` to their spec, and their callers (the PRM bots, the backoffice) see 404 instead of
  400. 20 more places that answer 500 for a missing row keep 500 (`OR_500`).
- **Endpoints whose provider can fail add `502: json::Error`** to the spec where they return it.
  Today `as400Or503` answers a provider failure as 400.
- **No behaviour change for storage failures.** They already reach clients as 503, through
  `as400Or503` / `as503`.
- **Reads other services call that answer 404 for "not found" move to `json::optional<…>`** (or an
  empty list). Their callers' `OR_404` lines stay as they are.
- **#64 reworks its client overloads** to 13 and 14, on our services' client type only (16); its one
  billing conversion, the Payplace payout, is a third-party call and goes back to its `if`.

## Open points

1. **Prefix.** boxpp's macros are prefixed today (`BOXPP_HTTP`, `BOXPP_RMQ`). Abseil and Chromium use
   unprefixed `ASSIGN_OR_RETURN` / `RETURN_IF_ERROR`. Options:
   - unprefixed, short, as requested; a dependency defining the same names would clash;
   - `BOXPP_` everywhere;
   - `BOXPP_` defined, plus unprefixed aliases a service opts into with one include.
2. **Where it lives**: `<boxpp/service/ReturnMacros.hpp>` (a `*Macros.hpp` header may hold several
   macros, per `cpp-code.md`), and the names in `.clang-format`'s `Macros`.
3. **`return answer;`** instead of `return boxpp::ServiceResult<PspAnswer>::of(answer);` needs an
   implicit success conversion, as `std::expected` has. It's a second implicit conversion after
   `Failure`. Leave for later?
4. **Client errors that name their call**: the generated client writes "ledger playerBalances: HTTP 500
   …" itself, so no call site writes a prefix like `"the ledger's balances: " + …`. This is a
   generator change.
5. ~~**`OR_404` reads a client's 404 as "no value"**~~. Decided (14): between services a 404 is a
   failure, and "no value" is 200 with an empty value.
6. **`Failure`'s implicit conversion** to any `ServiceResult<T>`. The "strong types have no
   conversions" rule is about value types, and `Failure` is a return marker, not a value type. But it
   is the one implicit conversion this adds, so it needs the owner's yes.
7. **The expression form** (above): the owner leans to it. Its names (`OR_<status>`, `TRY`)
   and the `auto` exception need the owner's yes, together with the GCC/Clang-only cost.
8. **Error locations** (above): the `trace` field, `expose_error_trace`, `-ffile-prefix-map`, and
   whether a trace frame also names the function (`source_location::function_name()` is the whole
   signature, long with templates).
9. **Migration order**: boxpp's types, the macros and their tests first; then billing file by file
   (with the spec changes above); then the ledger.
10. **Our services' client result**: its name (`ServiceClientResult<T>`?) and how the generator tells a
    boxpp service's spec from a third party's (where the spec lives, `spec/clients/…` or the service's
    own, or a key).
11. **Versions out of step during a deploy**: a 4xx nacks the message for good, and boxpp has no
    dead-letter queue, so a message caught between two versions is lost (logged). The usual answer
    is deploy order (the service called first); a dead-letter queue is the other.
