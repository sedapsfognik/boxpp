#include "billing/withdrawals/WithdrawalNotices.hpp"

#include "billing/core/Failures.hpp"
#include "billing/events/Events.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"

namespace billing::withdrawals
{

std::optional<BillingFailure> notifyBalanceUpdated(BillingTx& tx, const BillingSettings& settings, const BalanceUpdated::Fields& fields) noexcept
{
  const boxpp::CreateResult<BalanceUpdated> event = BalanceUpdatedValidator::create(fields);
  if (!event.model)
  {
    return internal("a BalanceUpdated event breaks its model: " + event.error.value_or(""));
  }
  return events::balanceUpdated(tx, settings, *event.model);
}

std::optional<FundsOrZero> deltaOf(const PaymentTransactionData& row) noexcept
{
  const std::optional<billing_api::CentsOrZero> amount = billing_api::CentsOrZero::create(row.amount().value()).value;
  if (!amount)
  {
    return std::nullopt;
  }
  const boxpp::CreateResult<FundsOrZero> funds = FundsOrZeroValidator::create(FundsOrZero::Fields{
    .money_type_id = row.money_type_id(),
    .currency_id   = row.currency_id(),
    .amount        = *amount,
  });
  return funds.model ? std::optional<FundsOrZero>(*funds.model) : std::nullopt;
}

} // namespace billing::withdrawals
