#include "billing/providers/insideex/InsideExWebhooks.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/Outcome.hpp"
#include "billing/crypto/Hashing.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/money/Amounts.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/insideex/InsideExSignature.hpp"
#include "billing/providers/insideex/InsideExStatuses.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/InsideExStatusConversions.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/providers/InsideExCallbackDataValidator.hpp"
#include "generated/cpp/models/providers/InsideExSettings.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include <boxpp/EnumConversions.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::providers::insideex
{

namespace
{

constexpr billing_api::PspId insideEx = billing_api::PspId::InsideEx;

std::string compactText(const nlohmann::json& json) noexcept
{
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// The callback inside today's envelope {"data": "<JSON text>"} (DepositAPI.cpp:1561-1567,
/// WithdrawalAPI.cpp:1933-1940).
Outcome<nlohmann::json> callbackOf(const std::string& body) noexcept
{
  const nlohmann::json envelope = nlohmann::json::parse(body, nullptr, false);
  if (envelope.is_discarded())
  {
    // Today's BodyValidator (AccountAPI.cpp:511-532).
    return Outcome<nlohmann::json>::fail(badRequest("body is not a valid json: " + body));
  }
  if (!envelope.contains("data"))
  {
    return Outcome<nlohmann::json>::fail(badRequest("missing main 'data' field"));
  }
  const std::string* const text = envelope.at("data").get_ptr<const std::string*>();
  if (text == nullptr)
  {
    // TODO(billing): today get<std::string>() throws when `data` isn't a string (a 500); whether InsideEx
    // really double-encodes its callbacks is not provable from the code (bug B13): if it sends an object,
    // every callback fails, today as here. Today: DepositAPI.cpp:1566, WithdrawalAPI.cpp:1939.
    return Outcome<nlohmann::json>::fail(internal("InsideEx callback: 'data' is not a JSON string"));
  }
  const nlohmann::json callback = nlohmann::json::parse(*text, nullptr, false);
  if (callback.is_discarded())
  {
    // TODO(billing): today json_t::parse throws (a 500); kept as a failure. Today: DepositAPI.cpp:1566.
    return Outcome<nlohmann::json>::fail(internal("InsideEx callback: 'data' is not JSON"));
  }
  return Outcome<nlohmann::json>::of(callback);
}

/// Today's checks before anything is read (InsideExPp.cpp:272-293, 485-499).
std::optional<BillingFailure> checkSignature(const nlohmann::json& callback, const std::string& apiKey) noexcept
{
  if (!callback.contains("data"))
  {
    return badRequest("missing 'data'");
  }
  const nlohmann::json::const_iterator found = callback.find("signature");
  const bool present                         = found != callback.end();
  if (present && !found->is_string())
  {
    // TODO(billing): today value("signature", "") throws on a non-string (a 500); kept as a failure.
    // Today: InsideExPp.cpp:277.
    return internal("InsideEx callback: 'signature' is not a string");
  }
  const std::string signature = present ? found->get<std::string>() : std::string();
  if (signature.empty())
  {
    return badRequest("could not extract 'signature'");
  }
  const std::optional<std::string> expected = callbackSignature(callback.at("data"), apiKey);
  if (!expected)
  {
    return internal("could not compute InsideEx's signature");
  }
  // TODO(billing): today's comparison is `==` (bug B20); this one takes constant time, same verdicts.
  if (!crypto::sameSignature(signature, *expected))
  {
    return badRequest("failed signature check");
  }
  return std::nullopt;
}

/// The fields today's code reads from `data`.
Outcome<InsideExCallbackData> dataOf(const nlohmann::json& callback) noexcept
{
  const boxpp::CreateResult<InsideExCallbackData> data = modelOfJson<InsideExCallbackData, InsideExCallbackDataValidator>(compactText(callback.at("data")));
  if (!data.model)
  {
    // TODO(billing): today a `data` that isn't an object, or a field read with value(key, "") that isn't
    // a string, throws (a 500); here it fails as Internal before the payment is looked up. Today:
    // InsideExPp.cpp:295, 336, 378, 436-437, 501, 533, 575-576.
    return Outcome<InsideExCallbackData>::fail(internal("InsideEx callback data: " + data.error.value_or("not valid")));
  }
  return Outcome<InsideExCallbackData>::of(*data.model);
}

/// The fee of the deposit's DepositLinkGeneratedByPaymentProvider row (today's scalar subquery `a`,
/// InsideExPp.cpp:300-317).
Outcome<std::int64_t> linkFeeOf(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const Outcome<std::vector<PaymentTransactionData>> rows = storage::history(tx, uuid);
  if (!rows.ok())
  {
    return Outcome<std::int64_t>::fail(*rows.failure);
  }
  std::uint64_t links = 0;
  std::int64_t fee    = 0;
  for (const PaymentTransactionData& row : *rows.value)
  {
    if (row.type_id() == billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider)
    {
      ++links;
      fee = row.fee().value();
    }
  }
  if (links > 1)
  {
    // TODO(billing): today the subquery has no LIMIT and MySQL refuses two link rows (bug B15, a 500);
    // kept. Today: InsideExPp.cpp:300-317.
    return Outcome<std::int64_t>::fail(internal("Subquery returns more than 1 row"));
  }
  // TODO(billing): a deposit without a link row reads its fee as 0 (bug B14: today's NULL check fires
  // only when the latest row is the link row, which here always has a fee, and a NULL is read as 0
  // otherwise). Today: InsideExPp.cpp:330-333, 449.
  return Outcome<std::int64_t>::of(fee);
}

/// The latest WithdrawalApprovedByPrm or WithdrawalApprovedByRiskManager row (today's
/// getLatestWithdrawalApprovalAmounts, WithdrawalApprovalLookup.cpp:11-33).
Outcome<std::optional<PaymentTransactionData>> approvalOf(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const Outcome<std::vector<PaymentTransactionData>> rows = storage::history(tx, uuid);
  if (!rows.ok())
  {
    return Outcome<std::optional<PaymentTransactionData>>::fail(*rows.failure);
  }
  std::optional<PaymentTransactionData> approval = std::nullopt;
  for (const PaymentTransactionData& row : *rows.value)
  {
    if (row.type_id() == billing_api::TransactionType::WithdrawalApprovedByPrm ||
        row.type_id() == billing_api::TransactionType::WithdrawalApprovedByRiskManager)
    {
      approval = row;
    }
  }
  return Outcome<std::optional<PaymentTransactionData>>::of(approval);
}

/// A callback's row: today's TransactionParams{type, fee, {}, InsideEx, {}, uuid, externalId, bodies,
/// bodies} with its amount in the base currency (formPaymentProviderBodies: the callback as both the
/// request and the response, bug B21).
Outcome<NewPaymentTransactionData> callbackRow(const PaymentTransactionData& previous,
                                               billing_api::TransactionType type,
                                               billing_api::Currency baseCurrency,
                                               std::int64_t amount,
                                               std::int64_t fee,
                                               const std::string& externalId,
                                               const std::string& bodies) noexcept
{
  const std::optional<billing_api::Cents> rowAmount    = payments::cents(amount);
  const std::optional<billing_api::CentsOrZero> rowFee = payments::centsOrZero(fee);
  const std::optional<billing_api::CentsOrZero> noTax  = payments::centsOrZero(0);
  if (!rowAmount || !rowFee || !noTax)
  {
    return Outcome<NewPaymentTransactionData>::fail(internal("InsideEx callback row: amount or fee out of range"));
  }
  NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, type);
  fields.money_type_id                     = billing_api::MoneyType::RealMoney;
  fields.currency_id                       = baseCurrency;
  fields.amount                            = *rowAmount;
  fields.fee                               = *rowFee;
  fields.country_tax                       = *noTax;
  fields.psp_id                            = insideEx;
  fields.player_payment_method_id          = std::nullopt;
  fields.payment_provider_transaction_id   = payments::pspTxId(externalId);
  fields.request_to_payment_provider       = payments::payload(bodies);
  fields.payment_provider_response         = payments::payload(bodies);
  return payments::newRow(fields);
}

/// The row's amount as a notification's delta; std::nullopt for a negative one, which isn't a FundsOrZero.
std::optional<FundsOrZero> deltaOf(const PaymentTransactionData& row) noexcept
{
  const std::optional<billing_api::CentsOrZero> amount = payments::centsOrZero(row.amount().value());
  if (!amount)
  {
    return std::nullopt;
  }
  return expectValid(FundsOrZeroValidator::create(FundsOrZero::Fields{
                       .money_type_id = row.money_type_id(),
                       .currency_id   = row.currency_id(),
                       .amount        = *amount,
                     }),
                     "FundsOrZero");
}

/// Today's notifyBalanceUpdated after the row (and notifyBonusesUpdated after an approved deposit).
std::optional<BillingFailure> notifyPlayer(
  BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row, billing_api::UpdateBalanceReason reason, bool approvedDeposit) noexcept
{
  const BalanceUpdated event = expectValid(BalanceUpdatedValidator::create(BalanceUpdated::Fields{
                                             .player_id         = row.player_id(),
                                             .reason            = reason,
                                             .transaction_uuid  = row.uuid(),
                                             .psp_id            = insideEx,
                                             .delta             = approvedDeposit ? deltaOf(row) : std::nullopt,
                                             .card_holder_name  = std::nullopt,
                                             .phone_number      = std::nullopt,
                                             .crypto_wallet     = std::nullopt,
                                             .failure_reason_id = std::nullopt,
                                             .resolution_id     = std::nullopt,
                                             .bonuses_updated   = approvedDeposit,
                                           }),
                                           "BalanceUpdated");
  return events::balanceUpdated(tx, settings, event);
}

/// The text of today's error when a row in ARS was asked of the balance code: the player has no ARS
/// balance, so updateBalance throws before writing (BalanceController.cpp:212-218).
std::string noArsBalanceText(const PaymentTransactionData& row) noexcept
{
  return "updateBalance: no balance found for player: " + std::to_string(row.player_id().value()) + " of type: RealMoney ARS";
}

std::optional<BillingFailure>
recordDeposit(Billing& billing, BillingTx& tx, const boxpp::Uuid& uuid, const InsideExCallbackData& data, const std::string& bodies) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, uuid);
  if (!latest.ok())
  {
    return latest.failure;
  }
  if (!*latest.value)
  {
    return badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuid.toString());
  }
  const PaymentTransactionData& previous = **latest.value;
  // TODO(billing): the found payment's provider and kind are not checked: another provider's uuid, or a
  // withdrawal's, would be processed (bug B22); kept. Today: InsideExPp.cpp:295.
  // TODO(billing): only an approved deposit is final: a callback after a decline or an expiry writes
  // another row; kept. Today: InsideExPp.cpp:324-328.
  if (previous.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return badRequest(billing_api::DepositErrorCode::DepositAlreadyFinished, "transaction is already finished");
  }
  const Outcome<std::int64_t> linkFee = linkFeeOf(tx, uuid);
  if (!linkFee.ok())
  {
    return linkFee.failure;
  }
  const std::string statusText                            = data.status().value_or("");
  const std::optional<billing_api::InsideExStatus> status = boxpp::fromString<billing_api::InsideExStatus>(statusText);
  if (!status)
  {
    return badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, "Failed to determine payment status - payment status is invalid or empty.");
  }
  const std::optional<billing_api::TransactionType> type = depositRowType(*status);
  if (!type)
  {
    // TODO(billing): review — changed from today: today's 3-argument BadRequestException throws while
    // building its JSON, so CONFIRMED answers 500 (bug B4); here it answers the 400 the code meant, with
    // the status. Today: InsideExPp.cpp:429-433, ApiException.cpp:10-14.
    return badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, "Failed to determine payment status. Received status: " + statusText);
  }
  const std::string currencyText                      = data.currency().value_or("");
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(currencyText);
  // TODO(billing): the paid amount is (int64)(double(text) * 100), which truncates (bug B10, "1224.29" →
  // 122428); kept. Today: InsideExPp.cpp:437.
  const std::optional<std::int64_t> amount = money::centsTruncated(data.amount().value_or(""));
  if (!amount)
  {
    // TODO(billing): today boost::lexical_cast throws on an amount that isn't a number (a 500); kept as a
    // failure. Today: InsideExPp.cpp:437.
    return internal("bad lexical cast: source type value could not be interpreted as target");
  }
  if (!currency)
  {
    // Today an unknown code is Currency::Invalid, whose conversion fails and whose failure row the balance
    // code refuses (no such balance): a 500, nothing written.
    return internal("InsideEx callback: unknown currency '" + currencyText + "'");
  }
  // TODO(billing): every status converts the paid amount at the current rate, PENDING and CANCELED too:
  // the rate service being down fails an informational callback (bug B23); kept. Today: InsideExPp.cpp:440-451.
  const Outcome<std::int64_t> paid = billing.exchange().toBase(*amount, *currency);
  if (!paid.ok())
  {
    // TODO(billing): today's failure row (DepositCurrencyConversionFailed) is in the paid currency (ARS),
    // which the player has no balance in: updateBalance throws before writing it, and the callback
    // answers 500 with nothing written. Kept: no row. Today: InsideExPp.cpp:343-376, 440-447.
    return internal(*currency == billing_api::Currency::ARS ? noArsBalanceText(previous) : "to base currency funds: " + paid.failure->description());
  }
  // TODO(billing): the credit is the provider-reported amount at today's rate minus the link's fee: rate
  // drift between the link and the callback changes it, and InsideEx may report more than was asked
  // (the old test pays 800 for a 500 request and expects 800 credited); kept. Today: InsideExPp.cpp:449-451.
  const std::int64_t delta = *paid.value - *linkFee.value;
  const Outcome<NewPaymentTransactionData> row =
    callbackRow(previous, *type, billing.exchange().baseCurrency(), delta, *linkFee.value, data.transaction_id().value_or(""), bodies);
  if (!row.ok())
  {
    return row.failure;
  }
  const bool approved = *type == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  // TODO(billing): a delta of 0 or less credits nothing here (no posting); today updateBalance would add
  // it, a negative one debiting the player. Today: BalanceController.cpp:1031-1060.
  const payments::LedgerEffect credit = [](const PaymentTransactionData& stored)
  {
    return ledger::depositApproved(stored, stored.amount().value());
  };
  const Outcome<PaymentTransactionData> recorded = payments::record(tx, billing.settings(), *row.value, approved ? credit : payments::LedgerEffect{});
  if (!recorded.ok())
  {
    return recorded.failure;
  }
  if (approved)
  {
    return notifyPlayer(tx, billing.settings(), *recorded.value, billing_api::UpdateBalanceReason::DepositApproveByPp, true);
  }
  if (*type == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider)
  {
    return notifyPlayer(tx, billing.settings(), *recorded.value, billing_api::UpdateBalanceReason::DepositDeclineByPp, false);
  }
  return std::nullopt;
}

/// The balance effect of a payout callback's row (BalanceController.cpp:343-364, 1258-1350).
payments::LedgerEffect payoutEffect(billing_api::TransactionType type) noexcept
{
  if (type == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider)
  {
    // TODO(billing): the payout takes approval amount + the latest row's fee from pending, though the
    // player's request held only the amount (the fee is inside it) and the fee is a base-currency fee
    // of another row: pending may not cover it (bug B9; today a logic_error, a 500); kept for the
    // ledger to refuse. Today: InsideExPp.cpp:582, 655-656; BalanceController.cpp:1315-1350.
    return [](const PaymentTransactionData& stored)
    {
      return ledger::withdrawalPaid(stored, stored.amount().value() + stored.fee().value(), stored.fee().value(), 0);
    };
  }
  if (type == billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider)
  {
    // withdrawalCancel with UpdateBalanceParams' fee and tax empty: the amount alone goes back.
    return [](const PaymentTransactionData& stored)
    {
      return ledger::withdrawalReturned(stored, stored.amount().value(), billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp);
    };
  }
  return payments::LedgerEffect{};
}

std::optional<BillingFailure>
recordPayout(Billing& billing, BillingTx& tx, const boxpp::Uuid& uuid, const InsideExCallbackData& data, const std::string& bodies) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, uuid);
  if (!latest.ok())
  {
    return latest.failure;
  }
  if (!*latest.value)
  {
    return badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + uuid.toString());
  }
  const PaymentTransactionData& previous = **latest.value;
  // TODO(billing): only "already paid out" is refused: a CANCELED after a CANCELED, or a CONFIRMED after
  // a CANCELED, writes another row (bug B7, today a double refund). Here the payment's lock serialises
  // concurrent callbacks, and a repeated decline's ledger posting carries the same idempotency key
  // ({uuid}:WithdrawalReturn), so the ledger returns the money once; the duplicate row stays. Today:
  // InsideExPp.cpp:518-525, 545-550.
  if (previous.type_id() == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider)
  {
    return badRequest(billing_api::WithdrawalErrorCode::WithdrawalAlreadyFinished, "transaction is already finished");
  }
  const Outcome<std::optional<PaymentTransactionData>> approval = approvalOf(tx, uuid);
  if (!approval.ok())
  {
    return approval.failure;
  }
  if (!*approval.value)
  {
    return internal(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "No initial withdrawal amount found");
  }
  const std::string statusText                            = data.status().value_or("");
  const std::optional<billing_api::InsideExStatus> status = boxpp::fromString<billing_api::InsideExStatus>(statusText);
  if (!status)
  {
    return badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus,
                      "Failed to determine payment status - payment status is invalid or empty.");
  }
  const std::optional<billing_api::TransactionType> type = withdrawalRowType(*status);
  if (!type)
  {
    // TODO(billing): review — changed from today: today's 3-argument BadRequestException throws while
    // building its JSON, so PROCESSING (a normal payout state), PAID and DISPUTE answer 500 and InsideEx
    // retries them (bug B4); here they answer the 400 the code meant, with the status. Today:
    // InsideExPp.cpp:568-572, ApiException.cpp:10-14.
    return badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus, "Failed to determine payment status. Received status " + statusText);
  }
  // TODO(billing): truncated to cents (bug B10); kept. Today: InsideExPp.cpp:576.
  const std::optional<std::int64_t> amount = money::centsTruncated(data.amount().value_or(""));
  if (!amount)
  {
    // TODO(billing): today boost::lexical_cast throws (a 500); kept as a failure. Today: InsideExPp.cpp:576.
    return internal("bad lexical cast: source type value could not be interpreted as target");
  }
  // "No currency data from callback :/": the amount is taken as ARS. It is converted only as a check:
  // the row moves the approval's amount. Today: InsideExPp.cpp:578-579, 623-631.
  const Outcome<std::int64_t> converted = billing.exchange().toBase(*amount, billing_api::Currency::ARS);
  if (!converted.ok())
  {
    // TODO(billing): today's failure row (WithdrawalConversionToPaymentProviderCurrencyFailed, a refund
    // with reason WithdrawalCurrencyToPpCurrencyConversionFail) is in ARS, which the player has no balance
    // in: updateBalance throws before writing it, and the callback answers 500 with nothing written. Kept:
    // no row. Today: InsideExPp.cpp:589-621, 625-631.
    return internal(noArsBalanceText(previous));
  }
  // The fee is the latest row's (the payout request's base-currency fee), not the approval's (bug B9).
  const Outcome<NewPaymentTransactionData> row = callbackRow(
    previous, *type, billing.exchange().baseCurrency(), (*approval.value)->amount().value(), previous.fee().value(), data.payout_id().value_or(""), bodies);
  if (!row.ok())
  {
    return row.failure;
  }
  const Outcome<PaymentTransactionData> recorded = payments::record(tx, billing.settings(), *row.value, payoutEffect(*type));
  if (!recorded.ok())
  {
    return recorded.failure;
  }
  switch (*type)
  {
    case billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider:
      return notifyPlayer(tx, billing.settings(), *recorded.value, billing_api::UpdateBalanceReason::WithdrawalApproveByPp, false);
    case billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider:
      return notifyPlayer(tx, billing.settings(), *recorded.value, billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp, false);
    case billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider:
      return notifyPlayer(tx, billing.settings(), *recorded.value, billing_api::UpdateBalanceReason::WithdrawalWebhookQueueByPp, false);
    default:
      // DepositLinkExpired: no notification, as today (WithdrawalAPI.cpp:1975-1979).
      return std::nullopt;
  }
}

} // namespace

std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept
{
  const std::optional<InsideExSettings>& settings = billing.settings().providers().insideex();
  if (!settings)
  {
    return internal("InsideEx has no settings (providers.insideex)");
  }
  const Outcome<nlohmann::json> callback = callbackOf(request.body());
  if (!callback.ok())
  {
    return callback.failure;
  }
  // TODO(billing): review — changed from today: builds with __ALLOW_BOTS__ accepted a deposit callback with
  // "is_test": "true" signed with the literal key "DummySecretKey", which credits money without paying;
  // here every callback is checked with the real key, whatever allow_test_mode says. Today:
  // InsideExPp.cpp:283-290.
  if (const std::optional<BillingFailure> refused = checkSignature(*callback.value, settings->api_key()))
  {
    return refused;
  }
  const Outcome<InsideExCallbackData> data = dataOf(*callback.value);
  if (!data.ok())
  {
    return data.failure;
  }
  const std::string uuidText            = data.value->order_id().value_or("");
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(uuidText).value;
  if (!uuid)
  {
    // Today the lookup by a text that is no uuid finds nothing.
    return badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuidText);
  }
  const std::string bodies                   = compactText(*callback.value);
  const std::optional<BillingFailure> failed = billing.storage().writeStatus(
    [&](BillingTx& tx) -> std::optional<BillingFailure>
    {
      return recordDeposit(billing, tx, *uuid, *data.value, bodies);
    });
  if (failed)
  {
    return failed;
  }
  // A posting the ledger doesn't take now stays in the outbox for chron/ledger_outbox.
  ledger::deliverFor(billing.storage(), billing.ledger(), *uuid);
  return std::nullopt;
}

std::optional<BillingFailure> withdrawalWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept
{
  const std::optional<InsideExSettings>& settings = billing.settings().providers().insideex();
  if (!settings)
  {
    return internal("InsideEx has no settings (providers.insideex)");
  }
  const Outcome<nlohmann::json> callback = callbackOf(request.body());
  if (!callback.ok())
  {
    return callback.failure;
  }
  if (const std::optional<BillingFailure> refused = checkSignature(*callback.value, settings->api_key()))
  {
    return refused;
  }
  const Outcome<InsideExCallbackData> data = dataOf(*callback.value);
  if (!data.ok())
  {
    return data.failure;
  }
  const std::string uuidText            = data.value->order_id().value_or("");
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(uuidText).value;
  if (!uuid)
  {
    return badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + uuidText);
  }
  const std::string bodies                   = compactText(*callback.value);
  const std::optional<BillingFailure> failed = billing.storage().writeStatus(
    [&](BillingTx& tx) -> std::optional<BillingFailure>
    {
      return recordPayout(billing, tx, *uuid, *data.value, bodies);
    });
  if (failed)
  {
    return failed;
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), *uuid);
  return std::nullopt;
}

} // namespace billing::providers::insideex
