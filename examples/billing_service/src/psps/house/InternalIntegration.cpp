#include "psps/house/InternalIntegration.hpp"

#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/requests/InternalDepositWebhookValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "psps/house/InternalDepositOrder.hpp"
#include "psps/house/InternalPayoutRequest.hpp"
#include "psps/house/InternalRows.hpp"
#include "psps/house/InternalWebhooks.hpp"
#include "psps/house/ManualPayout.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::house
{

namespace
{

/// The text today's conversion failure carries as its description: the error JSON its lambda built,
/// {"error":{"code":2,"description":…}} (InternalPp.cpp:65-67, 88).
std::string getConversionFailureText(const std::string& errorText) noexcept
{
  const nlohmann::json error = {
    {"error",
     {
       {"code", static_cast<std::uint32_t>(billing_api::toInt(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed))},
       {"description", errorText},
     }},
  };

  return error.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// WithdrawalConversionToPaymentProviderCurrencyFailed (reason WithdrawalCurrencyToPpCurrencyConversionFail:
/// the amount back to available) with `errorText`, inside the approval's transaction.
std::optional<boxpp::ServiceError>
recordConversionFailed(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& original, const std::string& errorText) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> internalRow =
    getInternalRow(billing_api::PspId::Internal,
                   original.uuid(),
                   original.playerId(),
                   billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed,
                   original.moneyTypeId(),
                   original.currencyId(),
                   original.amount().value(),
                   std::nullopt,
                   std::nullopt,
                   errorText);

  if (!internalRow.ok())
  {
    return internalRow.error;
  }

  return payments::record(tx,
                          settings,
                          *internalRow.value,
                          [](const PaymentTransactionData& stored)
                          {
                            return ledger::withdrawalReturned(
                              stored, stored.amount().value(), billing_api::UpdateBalanceReason::WithdrawalCurrencyToPpCurrencyConversionFail);
                          })
    .error;
}

} // namespace

InternalIntegration::InternalIntegration(BillingService& billing) noexcept : billing_(billing)
{
}

billing_api::PspId InternalIntegration::getPsp() const noexcept
{
  return billing_api::PspId::Internal;
}

boxpp::ServiceResult<DepositStarted> InternalIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const boxpp::Uuid& transactionUuid = context.transactionUuid();
  return billing_.getStorage().write<DepositStarted>(
    [this, &context, &transactionUuid](BillingTx& tx) -> boxpp::ServiceResult<DepositStarted>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(transactionUuid);
      if (!latestRowLocked.ok())
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(boxpp::errorOf(latestRowLocked));
      }

      // TODO(billing): today these refusals are BadRequestExceptions (DepositNoTransactionUuid,
      // IncorrectPreviousTransactionTypeId) that the core turns into a LinkGenerationFailed row and a 500
      // DepositPreparationFailed with their text; here they are that answer at once and the core writes the row.
      // Today: InternalPp.cpp:181-197, DepositAPI.cpp:512-538.
      if (!latestRowLocked.value->has_value())
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(
          billing::internal(billing_api::DepositErrorCode::DepositPreparationFailed, "failed to find transaction by uuid: " + transactionUuid.value()));
      }

      const billing_api::TransactionType typeId = (*latestRowLocked.value)->typeId();
      const billing_api::TransactionType next   = billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider;
      if (!depositOrderAllowed(typeId, next))
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(
          billing::internal(billing_api::DepositErrorCode::DepositPreparationFailed, getDepositOrderRefusal(typeId, next, transactionUuid)));
      }

      const Funds& funds = context.request().funds();

      const boxpp::ServiceResult<NewPaymentTransactionData> internalRow = getInternalRow(billing_api::PspId::Internal,
                                                                                         transactionUuid,
                                                                                         context.profile().playerId(),
                                                                                         next,
                                                                                         funds.moneyTypeId(),
                                                                                         funds.currencyId(),
                                                                                         funds.amount().value(),
                                                                                         std::nullopt,
                                                                                         std::nullopt,
                                                                                         std::nullopt);

      if (!internalRow.ok())
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(*internalRow.error);
      }

      const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing_.getSettings(), *internalRow.value);
      if (!recorded.ok())
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(*recorded.error);
      }

      return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                    .transactionUuid = transactionUuid,
                                                                    .url             = std::nullopt,
                                                                    .transactionId   = context.requestedRowId(),
                                                                  }),
                                                                  "DepositStarted"));
    });
}

boxpp::ServiceResult<PspAnswer> InternalIntegration::approveWithdrawalByPrm(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  // TODO(billing): the payout currency is UAH, hard-coded, whatever the provider's settings say; kept.
  // Today: InternalPp.cpp:77-82.
  if (const std::optional<boxpp::ServiceError> refused =
        checkPspCurrency(tx, billing_api::PspId::Internal, billing_api::Currency::UAH, "no payment provider currency match for player's withdraw currency"))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*refused);
  }

  const PaymentTransactionData& originalRow = context.originalRow();

  const boxpp::ServiceResult<std::int64_t> converted =
    billing_.getExchange().getFromBaseToPsp(originalRow.amount().value(), originalRow.currencyId(), billing_api::Currency::UAH);

  if (!converted.ok())
  {
    // TODO(billing): the reason after "to payment currency funds: " is billing's Exchange's text, not today's
    // ExchangeCalculator's. Today: InternalPp.cpp:84-90.
    const std::string errorText = "to payment currency funds: " + converted.error->message();
    // TODO(billing): the conversion-failure row (and its return of the money) is written and then rolled back
    // with the whole approval: it is never stored, as today (its "own" guard is a nested no-op, bug M11).
    // Today: InternalPp.cpp:36-69, 85-90; TransactionGuard.cpp:4-11.
    if (const std::optional<boxpp::ServiceError> failed = recordConversionFailed(tx, billing_.getSettings(), originalRow, errorText))
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(*failed);
    }

    return boxpp::ServiceResult<PspAnswer>::ofError(billing::internal(getConversionFailureText(errorText)));
  }

  // TODO(billing): no card is checked here, as today: the withdrawal request requires one for Internal.
  // Today: InternalPp.cpp:33-34.
  const std::string payoutRequestText = getPayoutRequestText(*converted.value, context.request().cardNumber().value_or(""), originalRow.uuid().value());
  return recordManualPayout(tx, billing_.getSettings(), context, billing_api::PspId::Internal, payoutRequestText);
}

std::optional<boxpp::ServiceError> InternalIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  // The body boxpp validated before the handler took only the request: the same model, the same 400 text.
  const boxpp::CreateResult<InternalDepositWebhook> modelOfJson = getModelOfJson<InternalDepositWebhook, InternalDepositWebhookValidator>(request.body());
  if (!modelOfJson.model)
  {
    return badRequest("Body validation error: " + modelOfJson.error.value_or("not valid"));
  }

  return recordDepositApproval(billing_, *modelOfJson.model);
}

} // namespace billing::psps::house
