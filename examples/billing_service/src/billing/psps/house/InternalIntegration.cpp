#include "billing/psps/house/InternalIntegration.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/psps/house/InternalDepositOrder.hpp"
#include "billing/psps/house/InternalPayoutRequest.hpp"
#include "billing/psps/house/InternalRows.hpp"
#include "billing/psps/house/InternalWebhooks.hpp"
#include "billing/psps/house/ManualPayout.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/requests/InternalDepositWebhookValidator.hpp"

#include <cstdint>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::house
{

namespace
{

/// The text today's conversion failure carries as its description: the error JSON its lambda built,
/// {"error":{"code":2,"description":…}} (InternalPp.cpp:65-67, 88).
std::string conversionFailureText(const std::string& errorText) noexcept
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
  const boxpp::ServiceResult<NewPaymentTransactionData> row = internalRow(billing_api::PspId::Internal,
                                                                          original.uuid(),
                                                                          original.player_id(),
                                                                          billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed,
                                                                          original.money_type_id(),
                                                                          original.currency_id(),
                                                                          original.amount().value(),
                                                                          std::nullopt,
                                                                          std::nullopt,
                                                                          errorText);
  if (!row.ok())
  {
    return row.error;
  }

  return payments::record(tx,
                          settings,
                          *row.value,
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

billing_api::PspId InternalIntegration::psp() const noexcept
{
  return billing_api::PspId::Internal;
}

boxpp::ServiceResult<DepositStarted> InternalIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const boxpp::Uuid& uuid = context.transaction_uuid();
  return billing_.storage().write<DepositStarted>(
    [this, &context, &uuid](BillingTx& tx) -> boxpp::ServiceResult<DepositStarted>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
      if (!latest.ok())
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(boxpp::errorOf(latest));
      }

      // TODO(billing): today these refusals are BadRequestExceptions (DepositNoTransactionUuid,
      // IncorrectPreviousTransactionTypeId) that the core turns into a LinkGenerationFailed row and a 500
      // DepositPreparationFailed with their text; here they are that answer at once and the core writes the row.
      // Today: InternalPp.cpp:181-197, DepositAPI.cpp:512-538.
      if (!latest.value->has_value())
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(
          billing::internal(billing_api::DepositErrorCode::DepositPreparationFailed, "failed to find transaction by uuid: " + uuid.value()));
      }

      const billing_api::TransactionType previous = (*latest.value)->type_id();
      const billing_api::TransactionType next     = billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider;
      if (!depositOrderAllowed(previous, next))
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(
          billing::internal(billing_api::DepositErrorCode::DepositPreparationFailed, depositOrderRefusal(previous, next, uuid)));
      }

      const Funds& funds                                        = context.request().funds();
      const boxpp::ServiceResult<NewPaymentTransactionData> row = internalRow(billing_api::PspId::Internal,
                                                                              uuid,
                                                                              context.profile().player_id(),
                                                                              next,
                                                                              funds.money_type_id(),
                                                                              funds.currency_id(),
                                                                              funds.amount().value(),
                                                                              std::nullopt,
                                                                              std::nullopt,
                                                                              std::nullopt);
      if (!row.ok())
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(*row.error);
      }

      const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing_.settings(), *row.value);
      if (!recorded.ok())
      {
        return boxpp::ServiceResult<DepositStarted>::ofError(*recorded.error);
      }

      return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                    .transaction_uuid = uuid,
                                                                    .url              = std::nullopt,
                                                                    .transaction_id   = context.requested_row_id(),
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

  const PaymentTransactionData& original = context.original_row();
  const boxpp::ServiceResult<std::int64_t> converted =
    billing_.exchange().fromBaseToPsp(original.amount().value(), original.currency_id(), billing_api::Currency::UAH);
  if (!converted.ok())
  {
    // TODO(billing): the reason after "to payment currency funds: " is billing's Exchange's text, not today's
    // ExchangeCalculator's. Today: InternalPp.cpp:84-90.
    const std::string errorText = "to payment currency funds: " + converted.error->message();
    // TODO(billing): the conversion-failure row (and its return of the money) is written and then rolled back
    // with the whole approval: it is never stored, as today (its "own" guard is a nested no-op, bug M11).
    // Today: InternalPp.cpp:36-69, 85-90; TransactionGuard.cpp:4-11.
    if (const std::optional<boxpp::ServiceError> failed = recordConversionFailed(tx, billing_.settings(), original, errorText))
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(*failed);
    }

    return boxpp::ServiceResult<PspAnswer>::ofError(billing::internal(conversionFailureText(errorText)));
  }

  // TODO(billing): no card is checked here, as today: the withdrawal request requires one for Internal.
  // Today: InternalPp.cpp:33-34.
  const std::string request = payoutRequestText(*converted.value, context.request().card_number().value_or(""), original.uuid().value());
  return recordManualPayout(tx, billing_.settings(), context, billing_api::PspId::Internal, request);
}

std::optional<boxpp::ServiceError> InternalIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  // The body boxpp validated before the handler took only the request: the same model, the same 400 text.
  const boxpp::CreateResult<InternalDepositWebhook> body = modelOfJson<InternalDepositWebhook, InternalDepositWebhookValidator>(request.body());
  if (!body.model)
  {
    return badRequest("Body validation error: " + body.error.value_or("not valid"));
  }

  return recordDepositApproval(billing_, *body.model);
}

} // namespace billing::psps::house
