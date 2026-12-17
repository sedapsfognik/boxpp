#include "billing/psps/payplay/PayplayWebhooks.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/money/Amounts.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/psps/payplay/PayplayErrorJson.hpp"
#include "billing/psps/payplay/PayplayStatuses.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/DepositErrorCodeConversions.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/enums/PayplayStatusConversions.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/psps/PayplayDepositTransactionValidator.hpp"
#include "generated/cpp/models/psps/PayplayWithdrawalTransactionValidator.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include <boxpp/EnumConversions.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::payplay
{

namespace
{

constexpr billing_api::PspId payplay = billing_api::PspId::Payplay;

/// Rolls the callback's transaction back and answers `failure`.
boxpp::ServiceResult<std::optional<boxpp::ServiceError>> rolledBack(const boxpp::ServiceError& failure) noexcept
{
  return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::ofError(failure);
}

/// Commits what the callback wrote, then answers `failure` (std::nullopt: 200). Today some failures are
/// answered after their row was committed in its own TransactionGuard.
boxpp::ServiceResult<std::optional<boxpp::ServiceError>> committed(const std::optional<boxpp::ServiceError>& failure) noexcept
{
  return boxpp::ServiceResult<std::optional<boxpp::ServiceError>>::of(failure);
}

std::string compactText(const nlohmann::ordered_json& json) noexcept
{
  return json.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
}

/// The fields today's code reads from `transaction`, as `Model`.
template<typename Model, typename Validator>
boxpp::ServiceResult<Model> transactionOf(const nlohmann::ordered_json& body) noexcept
{
  const boxpp::CreateResult<Model> transaction = modelOfJson<Model, Validator>(compactText(body.at("transaction")));
  if (!transaction.model)
  {
    // TODO(billing): today a `transaction` that isn't an object, or a field read with value(key, "") that
    // is null or not a string (bug 16), throws (a 500); here it fails as Internal before the payment is
    // looked up. Today: PayplayPp.cpp:273, 314, 355, 395-410, 475, 507, 543-544.
    return boxpp::ServiceResult<Model>::ofError(internal("Payplay callback transaction: " + transaction.error.value_or("not valid")));
  }

  return boxpp::ServiceResult<Model>::of(*transaction.model);
}

/// The fee of the deposit's DepositLinkGeneratedByPaymentProvider row (today's scalar subquery `a`,
/// PayplayPp.cpp:276-300).
boxpp::ServiceResult<std::int64_t> linkFeeOf(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = tx.history(uuid);
  if (!rows.ok())
  {
    return boxpp::ServiceResult<std::int64_t>::ofError(boxpp::errorOf(rows));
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
    // TODO(billing): today the subquery has no LIMIT and MySQL refuses two link rows (a 500); kept. Today:
    // PayplayPp.cpp:285-292.
    return boxpp::ServiceResult<std::int64_t>::ofError(internal("Subquery returns more than 1 row"));
  }

  // TODO(billing): a deposit without a link row reads its fee as 0 (today's NULL check fires only when the
  // latest row is the link row, which here always has a fee). Today: PayplayPp.cpp:308-312, 424.
  return boxpp::ServiceResult<std::int64_t>::of(fee);
}

/// The latest WithdrawalApprovedByPrm or WithdrawalApprovedByRiskManager row (today's
/// getLatestWithdrawalApprovalAmounts, WithdrawalApprovalLookup.cpp:11-33).
boxpp::ServiceResult<std::optional<PaymentTransactionData>> approvalOf(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = tx.history(uuid);
  if (!rows.ok())
  {
    return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::ofError(boxpp::errorOf(rows));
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

  return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::of(approval);
}

/// A callback's row: today's TransactionParams{type, fee, {}, Payplay, {}, uuid, externalId, bodies,
/// bodies} with `amount` in RealMoney `currency` (formPspBodies: the callback as both the
/// request and the response).
boxpp::ServiceResult<NewPaymentTransactionData> callbackRow(const PaymentTransactionData& previous,
                                                            billing_api::TransactionType type,
                                                            billing_api::Currency currency,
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
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(internal("Payplay callback row: amount or fee out of range"));
  }

  NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, type);
  fields.money_type_id                     = billing_api::MoneyType::RealMoney;
  fields.currency_id                       = currency;
  fields.amount                            = *rowAmount;
  fields.fee                               = *rowFee;
  fields.country_tax                       = *noTax;
  fields.psp_id                            = payplay;
  fields.player_payment_method_id          = std::nullopt;
  fields.psp_transaction_id                = payments::pspTxId(externalId);
  fields.request_to_psp                    = payments::payload(bodies);
  fields.psp_response                      = payments::payload(bodies);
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

  return expectValid(FundsOrZeroValidator::create({
                       .money_type_id = row.money_type_id(),
                       .currency_id   = row.currency_id(),
                       .amount        = *amount,
                     }),
                     "FundsOrZero");
}

/// Today's notifyBalanceUpdated after the row (and notifyBonusesUpdated after an approved deposit).
std::optional<boxpp::ServiceError> notifyPlayer(
  BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row, billing_api::UpdateBalanceReason reason, bool approvedDeposit) noexcept
{
  const BalanceUpdated event = expectValid(BalanceUpdatedValidator::create({
                                             .player_id         = row.player_id(),
                                             .reason            = reason,
                                             .transaction_uuid  = row.uuid(),
                                             .psp_id            = payplay,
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

/// The amount of the external_currencies entry in `currency` (PayplayPp.cpp:394-410), or the failure.
boxpp::ServiceResult<std::int64_t> paidAmountOf(const PayplayDepositTransaction& transaction, billing_api::Currency currency) noexcept
{
  const std::vector<PayplayExternalCurrency> entries = transaction.external_currencies().value_or(std::vector<PayplayExternalCurrency>{});
  for (const PayplayExternalCurrency& entry : entries)
  {
    if (boxpp::fromString<billing_api::Currency>(entry.currency().value_or("")) == currency)
    {
      // "amount already calculated with fee". TODO(billing): (int64)(double(text) * 100) truncates a cent
      // (bug 8, "10.29" → 1028); kept. Today: PayplayPp.cpp:409-410.
      const std::optional<std::int64_t> cents = money::centsTruncated(entry.amount().value_or(""));
      if (!cents)
      {
        // TODO(billing): today boost::lexical_cast throws (a 500); kept as a failure. Today: PayplayPp.cpp:410.
        return boxpp::ServiceResult<std::int64_t>::ofError(internal("bad lexical cast: source type value could not be interpreted as target"));
      }

      return boxpp::ServiceResult<std::int64_t>::of(*cents);
    }
  }

  // TODO(billing): the currency looked for is the latest row's: a row in another currency than the USD the
  // top-up was priced in matches no entry (bug 15); kept. Today: PayplayPp.cpp:394-406.
  return boxpp::ServiceResult<std::int64_t>::ofError(
    badRequest(billing_api::DepositErrorCode::FundsInvalidCurrency, "No correct fiat currency provided among 'external_currency'"));
}

boxpp::ServiceResult<std::optional<boxpp::ServiceError>>
recordDeposit(BillingService& billing, BillingTx& tx, const boxpp::Uuid& uuid, const PayplayDepositTransaction& transaction, const std::string& bodies) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
  if (!latest.ok())
  {
    return rolledBack(boxpp::asServiceError(boxpp::errorOf(latest)));
  }

  if (!*latest.value)
  {
    return rolledBack(badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + uuid.toString()));
  }

  const PaymentTransactionData& previous = **latest.value;
  // TODO(billing): the found payment's provider and kind are not checked: another provider's uuid would be
  // processed; kept. Today: PayplayPp.cpp:273.
  if (previous.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return rolledBack(badRequest(billing_api::DepositErrorCode::DepositAlreadyFinished, "transaction is already finished"));
  }

  const boxpp::ServiceResult<std::int64_t> linkFee = linkFeeOf(tx, uuid);
  if (!linkFee.ok())
  {
    return rolledBack(*linkFee.error);
  }

  const std::string statusText                           = transaction.status().value_or("");
  const std::optional<billing_api::PayplayStatus> status = boxpp::fromString<billing_api::PayplayStatus>(statusText);
  if (!status)
  {
    return rolledBack(
      badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, "Failed to determine payment status - payment status is invalid or empty."));
  }

  const std::optional<billing_api::TransactionType> type = depositRowType(*status);
  if (!type)
  {
    // TODO(billing): review — changed from today: today's 3-argument BadRequestException throws while
    // building its JSON, so DECLINED and PENDING_WITHDRAWAL answer 500; here they answer the 400 the code
    // meant, with the status. Today: PayplayPp.cpp:387-391, ApiException.cpp:10-14.
    return rolledBack(
      badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, "Failed to determine payment status. Received status: " + statusText));
  }

  const billing_api::Currency currency            = previous.currency_id();
  const boxpp::ServiceResult<std::int64_t> amount = paidAmountOf(transaction, currency);
  if (!amount.ok())
  {
    return rolledBack(*amount.error);
  }

  const std::string orderId                     = transaction.order_id().value_or("");
  const boxpp::ServiceResult<std::int64_t> paid = billing.exchange().toBase(*amount.value, currency);
  if (!paid.ok())
  {
    // Today's depositCurrencyConversionFail: its row of the paid funds, committed in its own guard, then
    // a 500 (PayplayPp.cpp:321-354, 413-420).
    const std::string errorText = "to base currency funds: " + paid.error->message();
    const boxpp::ServiceResult<NewPaymentTransactionData> row =
      callbackRow(previous, billing_api::TransactionType::DepositCurrencyConversionFailed, currency, *amount.value, 0, orderId, bodies);
    if (!row.ok())
    {
      return rolledBack(*row.error);
    }

    const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing.settings(), *row.value);
    if (!recorded.ok())
    {
      return rolledBack(*recorded.error);
    }

    const std::string thrown = errorJson(billing_api::toInt(billing_api::DepositErrorCode::DepositCurrencyConversionFailed), errorText);
    return committed(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, thrown));
  }

  // "Player should receive exactly paid amount on webhook approval": the credit is the paid amount, the
  // link's fee recorded beside it, not deducted (PayplayPp.cpp:422-424).
  const boxpp::ServiceResult<NewPaymentTransactionData> row =
    callbackRow(previous, *type, billing.exchange().baseCurrency(), *paid.value, *linkFee.value, orderId, bodies);
  if (!row.ok())
  {
    return rolledBack(*row.error);
  }

  const bool approved                 = *type == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const payments::LedgerEffect credit = [](const PaymentTransactionData& stored)
  {
    return ledger::depositApproved(stored, stored.amount().value());
  };

  const boxpp::ServiceResult<PaymentTransactionData> recorded =
    payments::record(tx, billing.settings(), *row.value, approved ? credit : payments::LedgerEffect{});
  if (!recorded.ok())
  {
    return rolledBack(*recorded.error);
  }

  if (approved)
  {
    if (const std::optional<boxpp::ServiceError> notified =
          notifyPlayer(tx, billing.settings(), *recorded.value, billing_api::UpdateBalanceReason::DepositApproveByPp, true))
    {
      return rolledBack(*notified);
    }
  }

  return committed(std::nullopt);
}

/// The balance effect of a payout callback's row (BalanceController.cpp:343-364, 1258-1350).
payments::LedgerEffect payoutEffect(billing_api::TransactionType type) noexcept
{
  if (type == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider)
  {
    // TODO(billing): the payout takes approval amount + the latest row's fee from pending (bug 9: the fee
    // of the request-approved row, in USDT, where 4bill takes the approval's); kept. It is 0 today
    // (withdrawal_fee_ratio 0). Today: PayplayPp.cpp:548, 599-660; BalanceController.cpp:1315-1350.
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

boxpp::ServiceResult<std::optional<boxpp::ServiceError>> recordPayout(
  BillingService& billing, BillingTx& tx, const boxpp::Uuid& uuid, const PayplayWithdrawalTransaction& transaction, const std::string& bodies) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
  if (!latest.ok())
  {
    return rolledBack(boxpp::asServiceError(boxpp::errorOf(latest)));
  }

  if (!*latest.value)
  {
    return rolledBack(badRequest(billing_api::WithdrawalErrorCode::WithdrawalNoTransactionUuid, "No transaction found by uuid: " + uuid.toString()));
  }

  const PaymentTransactionData& previous = **latest.value;
  // TODO(billing): only "already paid out" is refused: a DECLINED after a DECLINED, or a COMPLETE after a
  // DECLINED, writes another row (bug 3, today a double refund). Here the payment's lock serialises
  // concurrent callbacks, and a repeated decline's ledger posting carries the same idempotency key
  // ({uuid}:WithdrawalReturn), so the ledger returns the money once; the duplicate row stays. Today:
  // PayplayPp.cpp:496-499.
  if (previous.type_id() == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider)
  {
    return rolledBack(badRequest(billing_api::WithdrawalErrorCode::WithdrawalAlreadyFinished, "transaction is already finished"));
  }

  const boxpp::ServiceResult<std::optional<PaymentTransactionData>> approval = approvalOf(tx, uuid);
  if (!approval.ok())
  {
    return rolledBack(*approval.error);
  }

  if (!*approval.value)
  {
    return rolledBack(internal(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "No initial withdrawal amount found"));
  }

  const std::string statusText                           = transaction.status().value_or("");
  const std::optional<billing_api::PayplayStatus> status = boxpp::fromString<billing_api::PayplayStatus>(statusText);
  if (!status)
  {
    return rolledBack(badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus,
                                 "Failed to determine payment status - payment status is invalid or empty."));
  }

  const std::optional<billing_api::TransactionType> type = withdrawalRowType(*status);
  if (!type)
  {
    // TODO(billing): review — changed from today: today's 3-argument BadRequestException throws while
    // building its JSON (the status as a number, bug 12), so INIT and OPEN answer 500; here they answer the
    // 400 the code meant, with the status. Today: PayplayPp.cpp:536-540, ApiException.cpp:10-14.
    return rolledBack(
      badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus, "Failed to determine payment status. Received status " + statusText));
  }

  const std::string orderId = transaction.order().value_or("");
  // TODO(billing): truncated to cents (bug 8); kept. Today: PayplayPp.cpp:544.
  const std::optional<std::int64_t> amount = money::centsTruncated(transaction.value().value_or(""));
  if (!amount)
  {
    // TODO(billing): today boost::lexical_cast throws (a 500); kept as a failure. Today: PayplayPp.cpp:544.
    return rolledBack(internal("bad lexical cast: source type value could not be interpreted as target"));
  }

  const billing_api::Currency currency = previous.currency_id();
  const std::int64_t fee               = previous.fee().value();
  // The callback's value is converted only as a check: the row moves the approval's amount.
  const boxpp::ServiceResult<std::int64_t> converted = billing.exchange().toBase(*amount, currency);
  if (!converted.ok())
  {
    // Today's withdrawalCurrencyConversionFail: a WithdrawalConversionToPaymentProviderCurrencyFailed row,
    // committed in its own guard, whose reason (WithdrawalCurrencyToPpCurrencyConversionFail) returns its
    // amount to the player; then a 500 (PayplayPp.cpp:556-597, 600-606).
    // TODO(billing): the amount returned is the callback's value, not the approval's (the pending amount),
    // and the payout callback still pends; kept. Today: PayplayPp.cpp:597-606.
    const std::string errorText = "to base currency funds: " + converted.error->message();
    const boxpp::ServiceResult<NewPaymentTransactionData> row =
      callbackRow(previous, billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed, currency, *amount, fee, orderId, bodies);
    if (!row.ok())
    {
      return rolledBack(*row.error);
    }

    const payments::LedgerEffect returned = [](const PaymentTransactionData& stored)
    {
      return ledger::withdrawalReturned(stored, stored.amount().value(), billing_api::UpdateBalanceReason::WithdrawalCurrencyToPpCurrencyConversionFail);
    };

    const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing.settings(), *row.value, returned);
    if (!recorded.ok())
    {
      return rolledBack(*recorded.error);
    }

    // TODO(billing): a withdrawal failure with a deposit code (DepositCurrencyConversionFailed); kept.
    // Today: PayplayPp.cpp:605.
    const std::string thrown = errorJson(billing_api::toInt(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed), errorText);
    return committed(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, thrown));
  }

  const boxpp::ServiceResult<NewPaymentTransactionData> row =
    callbackRow(previous, *type, billing.exchange().baseCurrency(), (*approval.value)->amount().value(), fee, orderId, bodies);
  if (!row.ok())
  {
    return rolledBack(*row.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing.settings(), *row.value, payoutEffect(*type));
  if (!recorded.ok())
  {
    return rolledBack(*recorded.error);
  }

  const billing_api::UpdateBalanceReason reason =
    *type == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider   ? billing_api::UpdateBalanceReason::WithdrawalApproveByPp
    : *type == billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider ? billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp
                                                                                        : billing_api::UpdateBalanceReason::WithdrawalWebhookQueueByPp;
  if (const std::optional<boxpp::ServiceError> notified = notifyPlayer(tx, billing.settings(), *recorded.value, reason, false))
  {
    return rolledBack(*notified);
  }

  return committed(std::nullopt);
}

/// What both callbacks answer after recording (the commit delivered the posting).
std::optional<boxpp::ServiceError> answered(const boxpp::ServiceResult<std::optional<boxpp::ServiceError>>& done) noexcept
{
  if (!done.ok())
  {
    return done.error;
  }

  return *done.value;
}

} // namespace

boxpp::ServiceResult<PayplayDepositTransaction> depositTransactionOf(const nlohmann::ordered_json& body) noexcept
{
  return transactionOf<PayplayDepositTransaction, PayplayDepositTransactionValidator>(body);
}

boxpp::ServiceResult<PayplayWithdrawalTransaction> withdrawalTransactionOf(const nlohmann::ordered_json& body) noexcept
{
  return transactionOf<PayplayWithdrawalTransaction, PayplayWithdrawalTransactionValidator>(body);
}

std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing,
                                                         const boxpp::Uuid& uuid,
                                                         const PayplayDepositTransaction& transaction,
                                                         const nlohmann::ordered_json& body) noexcept
{
  const std::string bodies                                            = compactText(body);
  const boxpp::ServiceResult<std::optional<boxpp::ServiceError>> done = billing.storage().write<std::optional<boxpp::ServiceError>>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<std::optional<boxpp::ServiceError>>
    {
      return recordDeposit(billing, tx, uuid, transaction, bodies);
    });

  return answered(done);
}

std::optional<boxpp::ServiceError> recordPayoutCallback(BillingService& billing,
                                                        const boxpp::Uuid& uuid,
                                                        const PayplayWithdrawalTransaction& transaction,
                                                        const nlohmann::ordered_json& body) noexcept
{
  const std::string bodies                                            = compactText(body);
  const boxpp::ServiceResult<std::optional<boxpp::ServiceError>> done = billing.storage().write<std::optional<boxpp::ServiceError>>(
    [&](BillingTx& tx) -> boxpp::ServiceResult<std::optional<boxpp::ServiceError>>
    {
      return recordPayout(billing, tx, uuid, transaction, bodies);
    });

  return answered(done);
}

} // namespace billing::psps::payplay
