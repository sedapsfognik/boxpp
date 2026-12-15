#include "billing/providers/test/TestIntegration.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/money/Amounts.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/providers/test/TestRows.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"
#include "generated/cpp/models/ProviderAnswerValidator.hpp"
#include "generated/cpp/types/Url.hpp"

#include <nlohmann/json.hpp>

namespace billing::providers::test
{

namespace
{

/// Money in today's messages. TODO(billing): today's Funds::toString() writes the currency's symbol
/// ("$10.00"); here its name ("USD 10.00"). Today: games/engine/src/engine/money/Funds.cpp:32-66.
std::string moneyText(billing_api::Currency currency, std::int64_t cents) noexcept
{
  return billing_api::toStringStd(currency) + " " + money::decimalText(cents);
}

/// The deposit's next row, in its own transaction, as today's guards around each row
/// (TestsPaymentProviderAPI.cpp:51-139): the requested money, no payment method, no status check.
std::optional<BillingFailure>
appendDepositRow(Billing& billing, const DepositContext& context, billing_api::TransactionType type, const std::optional<std::string>& response) noexcept
{
  const Funds& funds                           = context.request().funds();
  const Outcome<NewPaymentTransactionData> row = testRow(context.transaction_uuid(),
                                                         context.profile().player_id(),
                                                         type,
                                                         funds.money_type_id(),
                                                         funds.currency_id(),
                                                         funds.amount().value(),
                                                         std::nullopt,
                                                         std::nullopt,
                                                         std::nullopt,
                                                         response);
  if (!row.ok())
  {
    return row.failure;
  }
  const NewPaymentTransactionData& newRow = *row.value;
  return billing.storage().writeStatus(
    [&billing, &newRow](BillingTx& tx) -> std::optional<BillingFailure>
    {
      return payments::record(tx, billing.settings(), newRow).failure;
    });
}

/// WithdrawalRequestDeclinedByPaymentProvider (reason WithdrawalRequestDeclineByPp: the original amount back
/// to available) with `response`, inside the approval's transaction.
std::optional<BillingFailure>
recordDeclined(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& original, const std::string& response) noexcept
{
  const Outcome<NewPaymentTransactionData> row = testRow(original.uuid(),
                                                         original.player_id(),
                                                         billing_api::TransactionType::WithdrawalRequestDeclinedByPaymentProvider,
                                                         original.money_type_id(),
                                                         original.currency_id(),
                                                         original.amount().value(),
                                                         std::nullopt,
                                                         std::nullopt,
                                                         std::nullopt,
                                                         response);
  if (!row.ok())
  {
    return row.failure;
  }
  return payments::record(tx,
                          settings,
                          *row.value,
                          [](const PaymentTransactionData& stored)
                          {
                            return ledger::withdrawalReturned(stored, stored.amount().value(), billing_api::UpdateBalanceReason::WithdrawalRequestDeclineByPp);
                          })
    .failure;
}

} // namespace

TestIntegration::TestIntegration(Billing& billing) noexcept : billing_(billing)
{
}

billing_api::PspId TestIntegration::provider() const noexcept
{
  return billing_api::PspId::Test;
}

Outcome<DepositStarted> TestIntegration::requestDeposit(const DepositContext& context) noexcept
{
  const DepositRequest& request = context.request();
  if (request.fail_funds_conversion().value_or(false))
  {
    const std::string text = "failed to convert funds: " + moneyText(request.funds().currency_id(), request.funds().amount().value());
    if (const std::optional<BillingFailure> failed =
          appendDepositRow(billing_, context, billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed, text))
    {
      return Outcome<DepositStarted>::fail(*failed);
    }
    return Outcome<DepositStarted>::fail(billing::internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, text));
  }
  if (request.fail_deposit_preparation().value_or(false))
  {
    // TODO(billing): review — changed from today: today the Test provider writes the
    // DepositLinkGenerationByPaymentProviderFailed row itself (no request text) and answers code 4; here it
    // answers DepositPreparationFailed and the core writes that row (with the request kept, as for a
    // throwing provider), so the row's request column differs. Today: TestsPaymentProviderAPI.cpp:79-110.
    return Outcome<DepositStarted>::fail(
      billing::internal(billing_api::DepositErrorCode::DepositPreparationFailed, "failed due to fail_deposit_preparation flag"));
  }
  if (const std::optional<BillingFailure> failed =
        appendDepositRow(billing_, context, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider, std::nullopt))
  {
    return Outcome<DepositStarted>::fail(*failed);
  }
  // TODO(billing): the Test provider's "payment page" is the platform's site, hard-coded as today.
  // Today: TestsPaymentProviderAPI.cpp:141.
  const std::optional<billing_api::Url> url = billing_api::Url::create(std::string("https://pokercasta.com")).value;
  return Outcome<DepositStarted>::of(expectValid(DepositStartedValidator::create(DepositStarted::Fields{
                                                   .transaction_uuid = context.transaction_uuid(),
                                                   .url              = url,
                                                   .transaction_id   = context.requested_row_id(),
                                                 }),
                                                 "DepositStarted"));
}

Outcome<ProviderAnswer> TestIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  const PaymentTransactionData& original = context.original_row();
  // TODO(billing): review — changed from today: the flags came from the approve request's body; here they
  // travel in the WithdrawalContext (docs/requests/test-internal-providers.md). Today: WithdrawalAPI.cpp:1643-1678.
  if (context.fail_funds_conversion().value_or(false))
  {
    // TODO(billing): the declined row (and its return of the money) is written and then rolled back with
    // the whole approval, as today's commitImmediately = false does: it is never stored. The code is a
    // DepositErrorCode in a withdrawal, as today. Today: TestsPaymentProviderAPI.cpp:155-176.
    const std::string text = "failed to convert funds: " + moneyText(original.currency_id(), original.amount().value());
    if (const std::optional<BillingFailure> failed = recordDeclined(tx, billing_.settings(), original, text))
    {
      return Outcome<ProviderAnswer>::fail(*failed);
    }
    return Outcome<ProviderAnswer>::fail(billing::internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, text));
  }
  if (context.fail_withdrawal_preparation().value_or(false))
  {
    // TODO(billing): rolled back with the approval like the one above. Today: TestsPaymentProviderAPI.cpp:180-202.
    if (const std::optional<BillingFailure> failed = recordDeclined(tx, billing_.settings(), original, "failed due to fail_withdrawal_preparation flag"))
    {
      return Outcome<ProviderAnswer>::fail(*failed);
    }
    return Outcome<ProviderAnswer>::fail(billing::internal(billing_api::WithdrawalErrorCode::WithdrawalPreparationFailed,
                                                           "test payment provider responded: failed due to fail_withdrawal_preparation flag"));
  }
  const Outcome<NewPaymentTransactionData> row = testRow(original.uuid(),
                                                         original.player_id(),
                                                         billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
                                                         original.money_type_id(),
                                                         original.currency_id(),
                                                         original.amount().value(),
                                                         std::nullopt,
                                                         std::nullopt,
                                                         std::nullopt,
                                                         std::string("test payment provider: withdrawal preparation successful"));
  if (!row.ok())
  {
    return Outcome<ProviderAnswer>::fail(*row.failure);
  }
  const Outcome<PaymentTransactionData> recorded = payments::record(tx, billing_.settings(), *row.value);
  if (!recorded.ok())
  {
    return Outcome<ProviderAnswer>::fail(*recorded.failure);
  }
  const nlohmann::json answer = {
    {"id", recorded.value->id().value()},
    {"uuid", recorded.value->uuid().value()},
  };
  return Outcome<ProviderAnswer>::of(expectValid(ProviderAnswerValidator::create(ProviderAnswer::Fields{
                                                   .answer = answer.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                                                 }),
                                                 "ProviderAnswer"));
}

} // namespace billing::providers::test
