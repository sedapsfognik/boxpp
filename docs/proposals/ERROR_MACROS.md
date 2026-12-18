# One line per failure, its status written there (proposal)

Status: **in progress.** The decisions below were taken in a discussion with the owner (2026-12-17 and
18). Built and merged: `TRY` and `OR_<status>` over storage calls (#62) and over our own results (#63);
the guide is [docs/RESULT_MACROS.md](../RESULT_MACROS.md). Merged too (#64, bf31933b): the contract
between our services (12–18), `ServiceClientResult`, `json::optional<Model>`, `third_party: true`, billing's
folds removed. Waiting: refusals (`RETURN_<status>_IF`), error locations. The "Open points" at the end still
need answers.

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
3. **The status is in the macro's name**: `OR_404(…)`. That makes more macros, all sharing one
   implementation, but every line says what it answers.
4. **A storage failure is always 503**, for reads and writes alike, including a lost commit. The
   storage error's type is still logged.
5. **A missing row is 404**, or **500** when the row must exist (we just wrote it, or another row
   points at it). Its absence is then a bug, not the caller's mistake.
6. ~~**The macro declares the variable.**~~ Replaced (2026-12-18) by the expression form: the value
   comes out of the macro, `const auto latestRowLocked = OR_404(…);` ("The form", below).

## Decided (the owner, 2026-12-18)

7. **`TRY` means "the call must get through", and nothing else.** A storage call that failed answers
   503; our own function's failure (a `ServiceResult`, a step's refusal) passes on with the status it
   chose. The value is as it was given: an optional stays optional, a write gives nothing (`TRY(write);`).
8. **`OR_<status>` is `TRY` and then a value.** The number is only ever what the line answers when the
   call got through and gave nothing. There is no `OR_503`: it read as "503 when empty" while it never
   checked for a value. The earlier drafts' `ASSIGN_OR_RETURN`, `RETURN_IF_FAILED` and
   `RETURN_503_IF_FAILED` are all `TRY`.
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

18. **A read answers `null`; a command on a missing record answers 404** (the owner, 2026-12-18; the rule
    is `.claude/rules/spec-dialect.md`, "Decided"):
    - a **read** only gives back what is stored (a record by its id, a lookup): nothing is an answer,
      `200: json::optional<Model>` with `null` (a list `[]`), and the caller decides with `TRY` /
      `OR_<status>`, as for its own storage. A read never answers 404 for a record it didn't find;
    - a **command** does something to a record the request names (approve, cancel, set, start a deposit for
      a player): the record isn't there, so 404 (`OR_404`);
    - a record **our own data points at** (a payment's player, the row just written) that isn't there is
      our bug: 500 (`OR_500`).
    The same answer for every caller. Between our services a 404 then always means the caller got
    something wrong, which its `TRY` answers as 500. Applied in #64: the demo's `GET /notes/{public_id}`,
    the ledger's `GET /entries/{journal_entry_id}`, billing's `GET /transactions/{uuid}` and its receipt id.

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

**The idea is Abseil's and Chromium's macros**, the established C++ form; **the form is SerenityOS's
`TRY`**, a statement expression. Our own additions are the status in the name and what a call that
didn't get through answers, by what was called: 503 our storage, 502 another of our services, our own
failure as it is. They are flagged as ours.

## The macros (built: #62, #63)

Two macros, in `<boxpp/service/ResultMacros.hpp>`. The guide with every shape and the services' real
lines is [docs/RESULT_MACROS.md](../RESULT_MACROS.md).

| Macro | Gives | The call didn't get through | The call gave nothing |
| --- | --- | --- | --- |
| `TRY(expr)` | the value as it was given: an optional stays optional, an array stays as it is, a write gives nothing (`TRY(write);`) | a storage call: 503. Our own function or a step: its failure as it chose it. Another of our services: 502, or 500 for its 4xx (13) | passed on: an empty optional or `[]` is a value |
| `OR_<status>(expr, [code,] message)` | the value inside: the optional's value, the array | as `TRY` | that status, with the message (and the service's error code) |

- **`<status>` is 400, 404, 409, 500 or 502.** There is no `OR_503` (8): 503 is what a storage call that
  failed answers, never "no value".
- **The number is only ever the answer for no value.** What a call that didn't get through answers
  depends on what was called (503 our storage, 502 another service), never on the macro's number.
- **`code` is optional**: today's `DepositErrorCode` / `WithdrawalErrorCode` (209 of billing's ~450
  errors carry one), answered as the Error body's `code`.
- **Not built yet (the owner, 2026-12-18: "we are not there yet"):** refusals, a condition rather than
  a call (`RETURN_<status>_IF(cond, [code,] message)`), and billing's `thrown()`. A refusal is a plain
  `if` returning its error until then.

## The form: a statement expression (decided 2026-12-18)

The value comes out of the macro, so the line reads like an ordinary initialisation and follows the
variable-naming rule (`cpp-code.md`, "Names": a variable takes the name of the getter it is
initialised from):

```cpp
const auto latestRowLocked = OR_404(tx.getLatestRowLocked(transactionUuid), "transaction not found by uuid: " + transactionUuid.value());
const auto allPlayerRows   = TRY(getStorage().getAllPlayerRows(player));
const auto answer          = TRY(integration->approveDepositByPrm(tx, transactionUuid, approvalComment));   // the callee's status
TRY(tx.lockPlayerDeposits(player));
```

Standard C++ can't do this: a `return` is a statement, and an initialiser must be an expression.
GCC and Clang can, with a **statement expression**, `({ … })`. The block's last expression is its value,
and a `return` inside it returns from the enclosing function:

```cpp
#define TRY(expr)                                                         \
  ({                                                                      \
    auto boxppResult = (expr);                                            \
    if (!boxpp::detail::gotThrough(boxppResult))                          \
    {                                                                     \
      return boxpp::Failure{boxpp::detail::callFailure(boxppResult)};     \
    }                                                                     \
    boxpp::detail::valueOfCall(std::move(boxppResult));                   \
  })
```

`OR_<status>` is the same with one more check, `hasValue`, answering `noValue(status, …)`.

This is a well-known pattern:
- SerenityOS / Ladybird write every fallible call as `auto file = TRY(Core::File::open(path));`.
- Boost.Outcome offers it as `BOOST_OUTCOME_TRYX` beside the standard `BOOST_OUTCOME_TRY(var, expr)`.
- The Linux kernel's macros are built on statement expressions.

What it cost, accepted with it:
- **boxpp is GCC/Clang only.** MSVC has no statement expressions, and `-Wpedantic` warns about them
  (boxpp builds with GCC in Docker and Clang on the Mac, without `-Wpedantic`).
- **`auto` on these lines.** The type comes from the macro, so `cpp-code.md`'s "`auto` only where the
  type is written on the same line" has an exception for them.
- **The value is moved out of a temporary** the macro owns, so it is a value, never a reference into it.
- **Pistache's `TRY` gives way** (9).

## Where it stands in billing

`BillingService::approveDepositByPrm` on `develop`
([ApproveDepositByPrm.cpp](../../examples/billing_service/src/service/ApproveDepositByPrm.cpp)) was 57
lines with five `if (!x.ok())` blocks, each converting the error through `errorOf` → `asServiceError` →
`ofError`. Now:

```cpp
const boxpp::ServiceResult<PspAnswer> approved = getStorage().write<PspAnswer>(
  [this, &transactionUuid, &approvalComment](billing::BillingTx& tx) -> boxpp::ServiceResult<PspAnswer>
  {
    const auto latestRowLocked = TRY(tx.getLatestRowLocked(transactionUuid));

    TRY(getPrmApprovalRefusal(transactionUuid, latestRowLocked));

    const billing_api::PspId pspId             = latestRowLocked->pspId();
    billing::PspIntegration* const integration = getIntegration(pspId);
    if (!integration)
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(billing::badRequest("can't handle payment provider: " + billing_api::toStringStd(pspId)));
    }

    const auto answer = TRY(integration->approveDepositByPrm(tx, transactionUuid, approvalComment));

    const auto latestRow = OR_500(tx.getLatestRow(transactionUuid), "deposit " + transactionUuid.value() + " has no row after its approval");

    TRY(announceDepositApproval(tx, getSettings(), pspId, latestRow, answer));

    return boxpp::ServiceResult<PspAnswer>::of(answer);
  });

return approved.ok() ? boxpp::ServiceResult<void>::of() : boxpp::ServiceResult<void>::ofError(as400Or503(*approved.error));
```

What is left, each waiting on a decision above:
- **The pointer `if`**: the macros read results, not pointers. A null integration is a refusal.
- **The refusal inside `getPrmApprovalRefusal`** (a missing row answers 400 there, today's API): refusals
  are not built yet.
- **The `as400Or503` at the end**: billing's folds go when its endpoints declare their real statuses
  (Consequences).

## How it works

- **One plain overload per result shape** in `boxpp::detail` (`detail/ResultMacroParts.hpp`), so the
  macros' bodies are the same for every call: `gotThrough` (did the call get through), `callFailure`
  (what it answers if not), `hasValue` (an optional with a value, a non-empty array), `valueOfCall` /
  `valueInside` (the value as given, the value inside). The shapes: `StorageResult<T>`,
  `ServiceResult<T>`, a step's `std::optional<ServiceError>`, and each with `void`, `std::optional<T>`
  and `std::vector<T>` where they apply. Our services' clients are next (16).
- **`boxpp::Failure{error}`** is what a macro returns. It converts to any `ServiceResult<T>` and to
  `std::optional<ServiceError>`, so a macro never spells `T`. This is the `std::unexpected` pattern.
- **The value is moved out**: no copy.
- **The message is built only on failure**, because the macro evaluates its argument inside the `if`.
  A long `"…" + uuid.value()` costs nothing on the success path.
- **Each macro's variable lives in its own `({ … })`**, so two macros can sit on adjacent lines, or
  one inside another's argument.
- **No throw** (`.claude/rules/cpp-code.md`): a macro only returns. It works in any function or lambda
  that returns a result type; inside a transaction's work that return rolls the transaction back.
- **A status the endpoint doesn't declare** is answered, as before, as boxpp's 500 with the failure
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
- `OR_<status>`, and `TRY` over a failed storage or client call (they decide the status), start the
  trace with their own line, as a refusal will;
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
- **Without a macro** (a hand-written error), the same works: the location goes in as a defaulted
  argument.

## What it replaces

| Today | With this |
| --- | --- |
| `ServiceResult<T>::ofError(boxpp::asServiceError(boxpp::errorOf(r)))` | `TRY(…)` (done, #62) |
| `if (!x.ok()) return x;` over our own results and steps | `TRY(…)` (done, #63) |
| a read, then `if (!*x.value)` → not found | `OR_<status>(…)` (done, #62) |
| `rolledBack(e)` (26 in the webhooks) | any macro: its return rolls the transaction back |
| `readFailure`, `recordAlone`'s first check, the `if (!x.ok())` blocks | one line each |
| `StorageResultAccess.hpp` (`valueOf`, `errorOf`) in operations | the macros |
| `as400Or503`, `as400Or502Or503`, `as404Or503`, `as503`, `as400`, `answered(result, fold)`, `Fold` | each endpoint's real statuses (12), with our services' clients (#64) |
| a client call's `if (r.statusCode == 404)` / `if (!r.ok())` | `TRY` / `OR_<status>` on our services' clients (13–16) |

## Consequences

- **API changes where billing answers 400 for "not found" today** (28 places, `OR_400` keeps that for
  now): these endpoints add `404: json::Error` to their spec, and their callers (the PRM bots, the
  backoffice) see 404 instead of 400. The places that answer 500 for a missing row keep 500 (`OR_500`).
- **Endpoints that call another of our services add `502: json::Error`**, and their callers see 502
  where `as400Or503` answers 400 or 503 today. Third-party providers come later (17).
- **No behaviour change for storage failures.** They already reach clients as 503, through
  `as400Or503` / `as503`.
- **Reads other services call that answer 404 for "not found" move to `json::optional<…>`** (or an
  empty list). Their callers' `OR_404` lines stay as they are.
- **#64 reworks its client overloads** to 13 and 14, on our services' client type only (16); its one
  billing conversion, the Payplace payout, is a third-party call and goes back to its `if`. account_service's
  profile becomes `json::optional<BillingPlayerProfile>`.
- **Billing's folds are gone (#64, the owner, 2026-12-18).** The spec declares 400, 404, 409, 502 and 503
  service-wide, and every failure answers its own status; `PlayerDirectory` and `LedgerPort` are gone too, the
  operations calling the account_service and ledger clients through `OR_404` / `OR_500` / `TRY`. A profile
  read whose player the request names is `OR_404`; one whose player comes from a payment billing holds is
  `OR_500` (5). Billing's HANDOVER, D24, lists what its API now answers differently.

## Open points

1. ~~**Prefix.**~~ Decided with #62: unprefixed, `TRY` and `OR_<status>`. Pistache's own `TRY` is the
   one clash so far (9).
2. ~~**Where it lives.**~~ Decided with #62: `<boxpp/service/ResultMacros.hpp>`.
3. **`return answer;`** instead of `return boxpp::ServiceResult<PspAnswer>::of(answer);` needs an
   implicit success conversion, as `std::expected` has. It's a second implicit conversion after
   `Failure`. Leave for later?
4. **Client errors that name their call**: the generated client writes "ledger playerBalances: HTTP 500
   …" itself, so no call site writes a prefix like `"the ledger's balances: " + …`. This is a
   generator change.
5. ~~**`OR_404` reads a client's 404 as "no value"**~~. Decided (14): between services a 404 is a
   failure, and "no value" is 200 with an empty value.
6. ~~**`Failure`'s implicit conversion**~~ to any `ServiceResult<T>`. Built with #62: `Failure` is a
   return marker, not a value type, so the "strong types have no conversions" rule doesn't cover it.
7. ~~**The expression form**~~. Decided (2026-12-18): `TRY` and `OR_<status>`, the `auto` exception and
   GCC/Clang only.
8. **Error locations** (above): the `trace` field, `expose_error_trace`, `-ffile-prefix-map`, and
   whether a trace frame also names the function (`source_location::function_name()` is the whole
   signature, long with templates).
9. **Migration order**: storage calls everywhere (#62, done) and billing's own results (#63, done);
   then calls to our services and the folds' removal (#64, done); refusals
   after that; third-party APIs last (17).
10. ~~**Our services' client result**~~. Built in #64: a boxpp service's client answers
    `boxpp::ServiceClientResult<T>` / `ServiceClientVoidResult`; a spec that describes a third party's API
    says `third_party: true` at its root, and its client keeps `boxpp::ClientResult<T>` /
    `ClientVoidResult`, which the macros don't take. A spec's location can't tell them apart (billing's
    build moves the ledger's spec into its `clients/` folder), so it is a key. A request a boxpp service's
    client refuses to send (its validator) is status 400, what the server would answer, so it reads as a
    refusal (500) and is never retried; a third party's stays 0.
11. **Versions out of step during a deploy**: a 4xx nacks the message for good, and boxpp has no
    dead-letter queue, so a message caught between two versions is lost (logged). The usual answer
    is deploy order (the service called first); a dead-letter queue is the other.
