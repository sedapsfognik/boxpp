# Porting account_service's payment code to billing_service

How the port is done, for whoever ports a piece (people and agents alike). The design is
`docs/DESIGN.md`; the old code, described piece by piece with file:line, is `docs/source-notes/`.

## The goal

**The same behaviour as today**: the same calls to the providers (URLs, fields, formats, signatures,
rounding), the same status rows in the same order, the same balance effects, the same error codes and
texts. Every bug found is either kept and marked, or (only for the few listed below) fixed and marked.
Polishing comes after this port.

### TODO markers

Every difference from ideal, kept or changed, is a `TODO(billing):` comment at the line it concerns,
with the old code's place:

```cpp
// TODO(billing): the fee is subtracted twice on non-approved rows; kept. Today: UnityFinancePp.cpp:403-412.
// TODO(billing): review — changed from today: the signature check was inverted (any unsigned webhook
// passed); here it is checked. Today: P2PayPp.cpp:283.
```

`grep -rn "TODO(billing)" examples/billing_service` is the list of everything to polish. Use
`TODO(boxpp):` for something boxpp should offer (a text response, form bodies, response headers), and
`TODO(account_service):` for something account_service must provide.

### What is fixed rather than kept

Only these, each with a "review — changed from today" TODO:

- **Anything that lets someone credit money without paying**: P2Pay's inverted signature check,
  Kvitum's `is_test` dummy key, the Test and Internal webhooks (moved behind the admin API key in the
  spec already), any webhook path that accepts a body without checking its signature where today's code
  meant to check it.
- **Concurrent duplicate webhooks**: every webhook and manager action reads the payment's latest row
  with `tx.getLatestRowLocked()` inside `storage().write(...)`, so the second of two concurrent
  callbacks sees the first one's row. The rest of the idempotency rule (a duplicate success answers 400,
  what counts as final) is kept as today.
- **Crashes** (null dereference, `.at()` on input, an unchecked JSON access): they become a `boxpp::ServiceError`.
- **Full card numbers in logs or stored rows**: mask them (first 6 + last 4) where today's code stores
  or logs a PAN.

Everything else, kept. When in doubt, keep and mark.

## The rules of the code

boxpp's rules apply in full: read `CLAUDE.md` (root), `.claude/rules/cpp-code.md` and
`.claude/rules/spec-dialect.md` before writing. The ones that matter most here:

- **No throw, no crash.** Every function `noexcept` (handlers aside). No `throw`, no `[]` (use
  `boxpp::elementAt`, `valueAt`, `.at()` only where a miss is a bug), no `substr` (`boxpp::slice`), no
  `std::stoi` (`std::from_chars`), no `.value()` on an optional (`*opt` after a check). nlohmann:
  `json::parse(text, nullptr, false)` then `is_discarded()`, `find()` / `is_…()` before `get<…>()`,
  `dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)`. Writing a nlohmann object needs
  `operator[]`: mark that line `// safe: <why>`.
- **The storage is the only door to the data.** Billing's storage is one class, `BillingStorage` (every
  read), and its transaction, `BillingTx` (everything done inside `storage().write(...)`: the locks, the
  appends, the at-least-once calls and the reads that must see the transaction), in `src/storage/`. It
  is written by AI and performance-tested, so its size doesn't matter: one header and one `.cpp` each,
  their helpers in `storage/detail/`, which nothing outside `storage/` includes. It takes and returns
  only generated models of the spec (`…Data` in `models/storage/`, the requests), strong types and
  enums. Business code never sees SQL, a table, a row or sqlpp11: a new query is a new member of the
  storage, never a query or a forwarding helper beside it.
- **One thing per file**, named after it, PascalCase; `.hpp` declares only (no bodies), `.cpp` defines,
  `.tpp` holds template bodies. Helpers only one `.cpp` uses go in its unnamed namespace.
- **Fixed-width integers only** (`std::int64_t`, `std::uint32_t`, …), never `int`, `long`, `size_t`.
- **`const` everything that doesn't change**, initialised in one statement; designated initialisers with
  a trailing comma, one member per line.
- **camelCase** functions and variables, **PascalCase** types, `trailing_` members, 2-space Allman braces,
  every `if`/`for` body braced. No abbreviations (`request`, not `req`).
- **Enums only from YAML** (`protocol/spec/enums/`), never a hand-written `enum` or a numeric constant
  standing for one. A provider's statuses are a `string_enum` (or `integer_enum`) in
  `protocol/spec/enums/psps/<provider>/`.
- **Models, not hand-written structs**: anything that carries data is a model in the spec.
- **Strong types never convert**: `.value()` only for text and arithmetic; arithmetic on strong numbers
  gives the primitive, typed again with `create()`.

## Where things go (per provider)

| What | Where |
| --- | --- |
| The provider's HTTP API, as a service spec (one server `api`) | `protocol/spec/clients/<Name>Api.yaml` → generated `<Name>ApiApiClient` |
| Its request/response/webhook models | `protocol/spec/models/psps/<dir>/<Name>….yaml` (every model name starts with the provider's name: model names are global) |
| Its enums (statuses, methods) | `protocol/spec/enums/psps/<dir>/<Name>….yaml` |
| Its settings | `protocol/spec/models/psps/<dir>/<Name>Settings.yaml` (the exact name `PspSettings.yaml` expects) |
| Its integration (the flows dispatch to it) | `src/psps/<dir>/<Name>Integration.hpp/.cpp`, class `billing::psps::<dir>::<Name>Integration : public billing::PspIntegration`, constructor `explicit <Name>Integration(BillingService& billing) noexcept` |
| Its webhooks and their signature checks | members of its integration (see "Webhooks" below); the steps they call (recording the row, parsing) in `src/psps/<dir>/<Name>Webhooks.hpp/.cpp` (or one file per webhook) |
| Its signing transport | `src/psps/<dir>/<Name>Transport.hpp/.cpp`, deriving `billing::SigningTransport` (or use `billing::HeaderTransport` for static headers) |
| Its status mapping, signature, amount helpers | one file each under `src/psps/<dir>/` |
| Its webhook handlers | `src/HttpCallbacks<Method><Path>.cpp` (the names below), one line each |
| Its tests | `tests/<Name>Test.cpp` (gtest; pure functions: signatures with the old tests' vectors, status maps, amounts) |

A handler only adapts: it calls one method of the service (`BillingService& service`, its first
parameter) and answers `Result::of(…)`. A webhook handler takes only the request as received and hands it
to the service's `depositWebhook` / `withdrawalWebhook` with the provider's PspId; the service finds the
provider's integration, which checks the signature over the exact bytes before the webhook reads
anything:

```cpp
#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostKvitumDepositWebhook.hpp"

#include "service/BillingService.hpp"
#include "generated/cpp/enums/PspId.hpp"

// POST /kvitum/deposit_webhook on `callbacks` (today's POST /public/kvitum/deposit_webhook): …

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::Kvitum, request));
}
```

Every webhook has this one form, the admin Test and Internal ones and 4bill's GETs included: what used to
come typed (a JSON body, 4bill's `{transaction_uuid}` path parameter) the integration reads from the
request with the same validator and the same 400 text boxpp's validation sent. A webhook several
integrations share (4bill's two methods, Payplace's three providers) belongs to their family base class
(`FourBillIntegration`, `PayplaceIntegration`); the handler names one of them.

`boxpp::HttpRequest` (`<boxpp/service/http/HttpRequest.hpp>`) gives `body()`, `headers()` (lower-cased
names), `header("x-signature")`, `formData()` (raw, not percent-decoded), `queryString()`.

## The foundation (use it, don't duplicate it)

| Need | Use |
| --- | --- |
| Return a value or a failure | `boxpp::ServiceResult<T>` (`<boxpp/service/ServiceResult.hpp>`); `std::optional<boxpp::ServiceError>` when there is no value (the service's method answers it as an `ServiceResult<void>`) |
| Make a `boxpp::ServiceError` | `logic/core/ServiceErrors.hpp`: boxpp's builders (`badRequest(text)`, `notFound`, `unavailable`, `badGateway` for a provider's failed payout, `internal(text)`) and billing's with today's error code, `badRequest(DepositErrorCode, text)`, `badRequest(WithdrawalErrorCode, text)`, `internal(code, text)` |
| Build a model that can't be refused | `billing::expectValid(Validator::create(...), "Name")` (`logic/core/ExpectValid.hpp`) |
| A model ↔ JSON text | `billing::getJson<M, MValidator>(m)`, `billing::getModelOfJson<M, MValidator>(text)` (`logic/core/ModelJson.hpp`) |
| The service | `BillingService& billing` (`src/service/BillingService.hpp`), the one object that holds everything: `settings()` (the settings model: every resource's and billing's own, `BillingSettings`), `storage()`, `ledger()`, `players()`, `exchange()`, `clientTransport()` (the one HTTP transport a provider's client wraps), `integration(provider)`. A handler gets it as `service` and calls one of its methods; there is no global |
| Read data | `billing.storage()` (`storage/BillingStorage.hpp`): one member per read, each on a connection of its own (`billing.storage().psp(id)`, `.history(uuid)`, `.getKycCards(player)`; the header is the list). Need a new query? Add a member to both classes (below), never SQL beside them |
| A database transaction | `billing.storage().write<T>([&](billing::BillingTx& tx) -> boxpp::ServiceResult<T> {...})`, `writeStatus(...)`; `read<T>(...)` for several reads on one connection. Return a failure to roll back. Inside, every query is a member of `tx` (`storage/BillingTx.hpp`), answering a `boxpp::StorageResult` that business code takes as `boxpp::ServiceResult<T>::of(tx.…)`: the same reads, the locks (`tx.getLatestRowLocked(uuid)` locks the payment), the appends (`payments::record`), the at-least-once calls (`tx.getLedgerAtLeastOnce(payment)`, `tx.getEventsAtLeastOnce()`) and the catalog's writes |
| Append a status row | `billing/payments/Recorder.hpp`: `payments::record(tx, billing.settings(), newRow, effect)`: the row, its event and its ledger posting, all in `tx` |
| Build a row | `logic/payments/Rows.hpp`: `getNextRowFields(previous, type)` then change fields, `getNewRow(fields)`; `cents()`, `getCentsOrZero()`, `payload(text)`, `getPspTxId(text)` |
| The balance effect of a row | `billing/ledger/LedgerRequests.hpp`: `depositApproved(row, cents)`, `withdrawalRequested(row, total)`, `withdrawalPaid(row, total, fee, tax)`, `withdrawalReturned(row, total, reason)`, `getWithdrawalWithheld(row, cents, reason)`, passed to `record()` as the effect: `[](const PaymentTransactionData& row) { return billing::ledger::depositApproved(row, row.amount().value()); }` |
| Post it after the commit | Nothing to call: the posting is an at-least-once call, delivered by boxpp right after the `write` commits and retried until the ledger takes or refuses it (a refused hold: `BillingService::onRefused`) |
| The player's balance | `billing.ledger().getAvailableBalance(player, moneyConfig)` |
| Notify the player's apps | `logic/events/Events.hpp`: `events::balanceUpdated(tx, settings, BalanceUpdated)`; fiscal receipts `events::fiscalReceiptRequested(tx, settings, json)` |
| Player data (e-mail, language, country, KYC) | `billing.players().profile(player)` (account_service) |
| Exchange and fees | `billing.exchange()` (`rate`, `convert`, `getFromBaseToPsp`, `toBase`), `logic/money/Fees.hpp` (`getPspFee`, `getCountryTax`), `logic/money/Amounts.hpp` (`getDecimalText`, `getWholeUnitsRoundedUp`, `getCentsTruncated`, `getCentsRounded`, `getCentsOfMajor`) |
| Hashes and MACs | `logic/crypto/Hashing.hpp` (md5/sha1/sha256/sha512 hex and base64, HMACs, base64, `sameSignature`) |
| Forms | `psps/transport/FormEncoding.hpp` (`percentDecode`, `percentEncode`, `decodeForm`, `encodeForm`), `psps/transport/FormModel.hpp` (`getFormModel<M, MValidator>(fields)`) |
| Provider authentication | `psps/transport/SigningTransport.hpp` (derive), `HeaderTransport.hpp` (static headers) |
| Call the provider | its generated client: `std::make_shared<billing_api::<Name>ApiApiClient>(transport, {}, "", baseUrl, std::chrono::milliseconds(…))`; one per integration, built in its constructor. Its methods take the request's `Fields` (`client_->getTransaction({.auth = …, .external_transaction_id = …})`) and build the model themselves: never build a request model only to pass it to a client; a refused value is the call's error |

Generated code: models are in the global namespace (`#include "generated/cpp/models/<folder>/<Model>.hpp"`,
validators `…Validator.hpp`), enums and strong types in `billing_api` (`generated/cpp/enums/<Enum>.hpp`,
conversions `…Conversions.hpp` with `billing_api::toStringStd`, `boxpp::fromString<E>`, `boxpp::fromInt<E>`;
`generated/cpp/types/<Type>.hpp`), clients `generated/cpp/clients/<Service><Server>Client.hpp`, the uuid
type `boxpp::Uuid` (`<boxpp/types/Uuid.hpp>`, `boxpp::generateUuid()` in `<boxpp/types/UuidGeneration.hpp>`).
A model's fields: `M::Fields` (designated, spec order), `MValidator::create(Fields)` → `boxpp::CreateResult<M>`
(`.model` a shared_ptr, `.error`); getters are the spec's snake_case names.

## Contracts between the core flows and the providers

- **requestDeposit** (`PspIntegration::requestDeposit(DepositContext)`): the core has validated the
  request, checked the limits and committed the `DepositRequestedByPlayer` row (`context.requested_row_id`,
  `context.transaction_uuid`). The provider writes every row today's provider writes (normally
  `DepositLinkGeneratedByPaymentProvider`, or its own failure rows such as `DepositCurrencyConversionFailed`)
  in its own `storage().write`, and answers `DepositStarted`. Where today's provider **throws** (the core
  then writes `DepositLinkGenerationByPaymentProviderFailed` with the exception's text and answers 500
  `DepositPreparationFailed`), the provider returns `internal(DepositErrorCode::DepositPreparationFailed,
  text)` and writes nothing: the core writes that row. Any other failure is passed on as is (the
  provider wrote its row). Today's 500s with `DepositCurrencyConversionFailed` are `internal(…)` too; the
  rest are `badRequest(…)`.
- **requestWithdrawal** (`PspIntegration::requestWithdrawal(tx, WithdrawalContext)`): runs inside the
  approval's transaction (the `WithdrawalApprovedByPrm` row is `context.approval_row`). The provider
  appends its rows with `payments::record(tx, …)`; a failure rolls the whole approval back (today's
  behaviour). Its `PspAnswer` is what today's approve endpoint answered. A failed payout is
  `badGateway(text)` (502).
- **approveDepositByPrm** (Payplace): inside the core's transaction, which has locked the payment.
- **Webhooks** are members of the integration. `PspIntegration::receiveDepositWebhook(request)` /
  `receiveWithdrawalWebhook(request)` (not virtual) run the direction's signature check,
  `checkDepositSignature` / `checkWithdrawalSignature` (default: nothing to check), and only when it holds
  the webhook, `depositWebhook` / `withdrawalWebhook` (default: NotFound). An integration overrides only
  what it has, privately; one key for both directions implements one check through the other. The check
  does everything today's code did up to and including the signature comparison, in the same order and
  with the same answers; the webhook reads the request again. Inside, one `storage().write(...)`:
  `getLatestRowLocked`, the checks today's code makes, the new row with `payments::record`, the balance
  event; the commit delivers the posting (boxpp's outbox).
- **Notifications** (today's `notifyBalanceUpdated` / `notifyBonusesUpdated`): `events::balanceUpdated` in
  the same transaction as the row, with the reason today's handler used.

## Checking your work

There is no compiler in reach while porting (the build is Docker, run once everything is in):

- `examples/billing_service/scripts/check-spec.sh` runs every generator on the composed spec: run it
  after every spec change, and it must say `spec OK`.
- Read the generated header of every model and client you use (the script prints where they are) to get
  the exact names and types.
- Re-read your C++ against the rules above before you finish.

## Don't touch

Files outside your assignment. If you need a change in a shared file (`BillingService.yaml`, a migration,
the foundation), write it in `docs/requests/<your area>.md` (what, where, why) and carry on as if it were
there; it is merged after.
