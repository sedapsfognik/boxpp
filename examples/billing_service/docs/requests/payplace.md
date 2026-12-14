# Requests from the Payplace port (PayplaceIban 18, PayplaceCard 19, PayplaceAppleGooglePay 20)

Shared changes the Payplace code needs or assumes. The code is written as if each were in.

## 1. Generated include paths of models and enums two folders deep (CMake / codegen)

`protocol/spec/models/providers/payplace/` and `protocol/spec/enums/providers/payplace/` (the places
PORTING_GUIDE.md names) don't build as the CMake stands:

- `boxpp_generate_protocol()` adds only the **first-level** `models/<sub>` folders as include directories
  (`cmake/BoxppCodegen.cmake`, `_MODEL_SUBDIR_INCLUDES`), and a generated model includes the models it nests
  by file name (`#include "PayplaceInvoiceDataValidator.hpp"`): `models/providers/payplace/` is not one of
  them.
- Enums are generated into `cpp/enums/<relative folder>/`, but the Payplace code (and the guide) include
  them flat, `"generated/cpp/enums/<Enum>.hpp"`; generated code includes them by bare name.
- A model two folders deep can't name an enum at all: `find_enum_spec` (`tools/boxpp_codegen/spec/enums.py`)
  looks for `enums/` at most one folder above the model's folder, so from `models/providers/payplace/` an
  enum-typed field is taken for a model (`#include "TransactionTypeValidator.hpp"`). The Payplace models
  therefore hold no enum: status-like fields are strings mapped by functions, and the fiscal receipt and
  `PayplaceMatch.held_as` keep the enums' numbers (`TODO(boxpp)` at each).

What the Payplace code assumes: models at `generated/cpp/models/providers/payplace/<Model>.hpp` (as the guide
says) and enums **flat** at `generated/cpp/enums/<Enum>.hpp` (as the guide says for enums). Either glob the
model folders recursively as include directories and generate every enum flat, or flatten `providers/<p>/`
in `cmake/BillingProtocol.cmake` (then the C++ includes drop `providers/payplace/`: one sed). Every provider
hits this. (Checked: every Payplace source and the test compile with `clang++ -std=c++20 -fsyntax-only
-Wall -Wextra` against the generated headers laid out that way.)

## 2. The core deposit flow: a provider's own DepositLinkGenerationByPaymentProviderFailed

Today Payplace writes its own `DepositLinkGenerationByPaymentProviderFailed` row (with its request, Payplace's
answer and the fee) when the invoice call fails, and then *returns* `{"error": {DepositPreparationFailed}}`
(no throw), so the core writes no second row and answers a generic 500 (PayplacePp.cpp:283-350,
DepositAPI.cpp:186-215). The contract makes `internal(DepositErrorCode::DepositPreparationFailed, …)` mean
"the core writes that row". So Payplace returns **`internal(text)` without a code** after writing its own row
(`PayplaceGateway::requestDeposit`, `creationFailed`): please make sure the core passes a code-less Internal
on without writing a row (it answers 500/503 as today's generic 500). Alternative: the core writes its row only
when the payment's latest row is still `context.requested_row_id`; then Payplace can return the code.

A failed currency conversion is different and matches the contract: Payplace writes
`DepositCurrencyConversionFailed` and returns `internal(DepositPreparationFailed, <today's error JSON>)`, so the
core writes its `DepositLinkGenerationByPaymentProviderFailed` after it, exactly as today (two rows).

The core refuses a Payplace deposit without KYC before calling `requestDeposit`; the integration checks it
again (the same refusal) so it stands alone.

## 3. The PRM deposit approval (`POST /deposits/approve`)

Written to the core's contract: `approveDepositByPrm` (18 and 19) writes, in the core's transaction, the
approval row with its `DepositApproved` posting, and answers today's JSON (`transaction_type`, `player_id`,
`transaction_uuid`, `delta`, `fiscal_request`); it emits neither the BalanceUpdated event nor the fiscal
receipt (the core does, from `fiscal_request`, not for IBAN). The core should call
`ledger::deliverFor(storage, ledger, uuid)` after its commit. AppleGooglePay keeps ProviderIntegration's
refusal.

## 4. The withdrawal approval (`finalizeWithdrawalApproval`)

- Today the KYC check and override for Payplace (`missing KYC personal data for playerId: N`, 400 code 19;
  card holder = KYC full name, document id = KYC tax id) is in the approval handler; here it is inside
  `requestWithdrawal` (from `context.profile.kyc`), so the core needs nothing Payplace-specific.
- The notification after the commit is the core's: today `WithdrawalRequestApproveByPp` for 18 and 19.
- `context.request.iban` must carry the IBAN to pay to (a stored payment method's full IBAN when the player
  chose one, as today's request handler resolves it, WithdrawalAPI.cpp:660-698); `context.request.card_number`
  the full card number.
- The Mastercard-only rule for card payouts (BC.cpp:2798-2806, `getMastercardBinRegex()`) is a request-time
  check of the core's; it is not in the Payplace code.

## 5. Settings (`ProvidersSettings.payplace: PayplaceSettings`)

`PayplaceSettings` replaces payments.payplace.*: `base_url`, the two callback URLs (billing's
`/payplace/deposit_webhook` and `/payplace/withdrawal_webhook` on `callbacks`), `result_url`, the two purposes,
`test_mode` (today's `api_env != "PROD"`), `skip_cardholder_check`, and `iban` / `card` with `payin` / `payout`
`{account_id, auth_api_key, private_api_key}` (secrets, from the environment). Please add a block to
`config/billing.example.json` (and the infra's environment) when the config is assembled;
`check_deposit_frequency_ms` is the spec's chron period now (15 s).

## 6. account_service (TODO(account_service))

- `BillingPlayerProfile.kyc.full_name` must be normalised as `KycAidClient` stores it (normalizeFullName):
  today Payplace normalises the name again before sending it (Payplace refuses malformed names); that
  700-line normaliser (api/utils/NameNormalizer.cpp) is not ported.
- `kyc.document_id` must be the tax id (RNOKPP), as today's KYC JSON's `document_id`; `kyc.raw` is stored
  on a `DepositCurrencyConversionFailed` row as today.
- Today's `notifyBonusesUpdated` after an approved deposit is `bonuses_updated = true` on the event.

## 7. Fiscal receipts

Payplace publishes today's `FiscalReceiptRequest` JSON (`PayplaceFiscalReceipt`) through
`events::fiscalReceiptRequested`, which wraps it in a `FiscalReceiptRequested` event on `rabbitmq/events`;
today the bare JSON goes to `rabbitmq.fiscal_processor_service_requests_queue`. Two differences the fiscal
processor must accept (or a bridge must undo): the envelope, and the numbers of `funds.currency`
(billing's ISO 4217 `Currency`, UAH = 980; today the engine's, UAH = 6).

## 8. Nice to have: `crypto::sha1Base64`

`billing/crypto/Hashing` has `sha256Base64` and `md5Base64` but no SHA1 one; the signature decodes
`sha1Hex` back to bytes (`PayplaceSignature.cpp`). A `sha1Base64(text)` beside the others would remove that.
