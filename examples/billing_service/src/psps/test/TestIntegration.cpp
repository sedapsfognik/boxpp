#include "psps/test/TestIntegration.hpp"

#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/requests/TestDepositWebhookValidator.hpp"
#include "generated/cpp/models/requests/TestWithdrawalWebhookValidator.hpp"
#include "generated/cpp/types/Url.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Amounts.hpp"
#include "psps/test/TestRows.hpp"
#include "psps/test/TestWebhooks.hpp"
#include "service/BillingService.hpp"

#include <nlohmann/json.hpp>

namespace billing::psps::test
{

namespace
{

/// Money in today's messages. TODO(billing): today's Funds::toString() writes the currency's symbol
/// ("$10.00"); here its name ("USD 10.00"). Today: games/engine/src/engine/money/Funds.cpp:32-66.
std::string getMoneyText(billing_api::Currency currency, std::int64_t cents) noexcept
{
  return billing_api::toStringStd(currency) + " " + money::getDecimalText(cents);
}

/// The deposit's next row, in its own transaction, as today's guards around each row
/// (TestsPspAPI.cpp:51-139): the requested money, no payment method, no status check.
std::optional<boxpp::ServiceError>
appendDepositRow(BillingService& billing, const DepositContext& context, billing_api::TransactionType type, const std::optional<std::string>& response) noexcept
{
  const Funds& funds = context.request().funds();

  const boxpp::ServiceResult<NewPaymentTransactionData> testRow = getTestRow(context.transaction_uuid(),
                                                                             context.profile().player_id(),
                                                                             type,
                                                                             funds.money_type_id(),
                                                                             funds.currency_id(),
                                                                             funds.amount().value(),
                                                                             std::nullopt,
                                                                             std::nullopt,
                                                                             std::nullopt,
                                                                             response);

  if (!testRow.ok())
  {
    return testRow.error;
  }

  const NewPaymentTransactionData& getNewRow = *testRow.value;
  return billing.getStorage().writeStatus(
    [&billing, &getNewRow](BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      return payments::record(tx, billing.getSettings(), newRow).error;
    });
}

/// WithdrawalRequestDeclinedByPaymentProvider (reason WithdrawalRequestDeclineByPp: the original amount back
/// to available) with `response`, inside the approval's transaction.
std::optional<boxpp::ServiceError>
recordDeclined(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& original, const std::string& response) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> testRow = getTestRow(original.uuid(),
                                                                             original.player_id(),
                                                                             billing_api::TransactionType::WithdrawalRequestDeclinedByPaymentProvider,
                                                                             original.money_type_id(),
                                                                             original.currency_id(),
                                                                             original.amount().value(),
                                                                             std::nullopt,
                                                                             std::nullopt,
                                                                             std::nullopt,
                                                                             response);

  if (!testRow.ok())
  {
    return testRow.error;
  }

  return payments::record(tx,
                          settings,
                          *testRow.value,
                          [](const PaymentTransactionData& stored)
                          {
                            return ledger::withdrawalReturned(stored, stored.amount().value(), billing_api::UpdateBalanceReason::WithdrawalRequestDeclineByPp);
                          })
    .error;
}

} // namespace

TestIntegration::TestIntegration(BillingService& billing) noexcept : billing_(billing)
{
}

billing_api::PspId TestIntegration::getPsp() const noexcept
{
  return billing_api::PspId::Test;
}

boxpp::ServiceResult<DepositStarted> TestIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const DepositRequest& request = context.request();
  if (request.fail_funds_conversion().value_or(false))
  {
    const std::string text = "failed to convert funds: " + getMoneyText(request.funds().currency_id(), request.funds().amount().value());
    if (const std::optional<boxpp::ServiceError> failed =
          appendDepositRow(billing_, context, billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed, text))
    {
      return boxpp::ServiceResult<DepositStarted>::ofError(*failed);
    }

    return boxpp::ServiceResult<DepositStarted>::ofError(billing::internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, text));
  }

  if (request.fail_deposit_preparation().value_or(false))
  {
    // TODO(billing): review — changed from today: today the Test provider writes the
    // DepositLinkGenerationByPaymentProviderFailed row itself (no request text) and answers code 4; here it
    // answers DepositPreparationFailed and the core writes that row (with the request kept, as for a
    // throwing provider), so the row's request column differs. Today: TestsPspAPI.cpp:79-110.
    return boxpp::ServiceResult<DepositStarted>::ofError(
      billing::internal(billing_api::DepositErrorCode::DepositPreparationFailed, "failed due to fail_deposit_preparation flag"));
  }

  if (const std::optional<boxpp::ServiceError> failed =
        appendDepositRow(billing_, context, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider, std::nullopt))
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(*failed);
  }

  // TODO(billing): the Test provider's "payment page" is the platform's site, hard-coded as today.
  // Today: TestsPspAPI.cpp:141.
  const std::optional<billing_api::Url> url = billing_api::Url::create(std::string("https://pokercasta.com")).value;
  return boxpp::ServiceResult<DepositStarted>::of(expectValid(DepositStartedValidator::create({
                                                                .transaction_uuid = context.transaction_uuid(),
                                                                .url              = url,
                                                                .transaction_id   = context.requested_row_id(),
                                                              }),
                                                              "DepositStarted"));
}

boxpp::ServiceResult<PspAnswer> TestIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  const PaymentTransactionData& original = context.original_row();
  // TODO(billing): review — changed from today: the flags came from the approve request's body; here they
  // travel in the WithdrawalContext (docs/requests/test-internal-psps.md). Today: WithdrawalAPI.cpp:1643-1678.
  if (context.fail_funds_conversion().value_or(false))
  {
    // TODO(billing): the declined row (and its return of the money) is written and then rolled back with
    // the whole approval, as today's commitImmediately = false does: it is never stored. The code is a
    // DepositErrorCode in a withdrawal, as today. Today: TestsPspAPI.cpp:155-176.
    const std::string text = "failed to convert funds: " + getMoneyText(original.currency_id(), original.amount().value());
    if (const std::optional<boxpp::ServiceError> failed = recordDeclined(tx, billing_.getSettings(), original, text))
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(*failed);
    }

    return boxpp::ServiceResult<PspAnswer>::ofError(billing::internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, text));
  }

  if (context.fail_withdrawal_preparation().value_or(false))
  {
    // TODO(billing): rolled back with the approval like the one above. Today: TestsPspAPI.cpp:180-202.
    if (const std::optional<boxpp::ServiceError> failed =
          recordDeclined(tx, billing_.getSettings(), original, "failed due to fail_withdrawal_preparation flag"))
    {
      return boxpp::ServiceResult<PspAnswer>::ofError(*failed);
    }

    return boxpp::ServiceResult<PspAnswer>::ofError(billing::internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed,
                                                                      "test payment provider responded: failed due to fail_withdrawal_preparation flag"));
  }

  const boxpp::ServiceResult<NewPaymentTransactionData> testRow = getTestRow(original.uuid(),
                                                                             original.player_id(),
                                                                             billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
                                                                             original.money_type_id(),
                                                                             original.currency_id(),
                                                                             original.amount().value(),
                                                                             std::nullopt,
                                                                             std::nullopt,
                                                                             std::nullopt,
                                                                             std::string("test payment provider: withdrawal preparation successful"));

  if (!testRow.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*testRow.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing_.getSettings(), *testRow.value);
  if (!recorded.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*recorded.error);
  }

  const nlohmann::json answer = {
    {"id", recorded.value->id().value()},
    {"uuid", recorded.value->uuid().value()},
  };

  return boxpp::ServiceResult<PspAnswer>::of(expectValid(PspAnswerValidator::create({
                                                           .answer = answer.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                                                         }),
                                                         "PspAnswer"));
}

std::optional<boxpp::ServiceError> TestIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  // The body boxpp validated before the handler took only the request: the same model, the same 400 text.
  const boxpp::CreateResult<TestDepositWebhook> modelOfJson = getModelOfJson<TestDepositWebhook, TestDepositWebhookValidator>(request.body());
  if (!modelOfJson.model)
  {
    return badRequest("Body validation error: " + modelOfJson.error.value_or("not valid"));
  }

  return recordDepositCallback(billing_, *modelOfJson.model);
}

std::optional<boxpp::ServiceError> TestIntegration::withdrawalWebhook(const boxpp::HttpRequest& request) noexcept
{
  const boxpp::CreateResult<TestWithdrawalWebhook> modelOfJson = getModelOfJson<TestWithdrawalWebhook, TestWithdrawalWebhookValidator>(request.body());
  if (!modelOfJson.model)
  {
    return badRequest("Body validation error: " + modelOfJson.error.value_or("not valid"));
  }

  return recordWithdrawalCallback(billing_, *modelOfJson.model);
}

} // namespace billing::psps::test
