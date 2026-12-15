#include "billing/psps/payplace/PayplaceCardIntegration.hpp"

namespace billing::psps::payplace
{

PayplaceCardIntegration::PayplaceCardIntegration(billing::Billing& billing) noexcept
  : PayplaceIntegration(billing)
  , gateway_(billing, billing_api::PspId::PayplaceCard)
{
}

billing_api::PspId PayplaceCardIntegration::psp() const noexcept
{
  return billing_api::PspId::PayplaceCard;
}

Outcome<DepositStarted> PayplaceCardIntegration::requestDeposit(const DepositContext& context) noexcept
{
  return gateway_.requestDeposit(context);
}

Outcome<PspAnswer> PayplaceCardIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  return gateway_.requestWithdrawal(tx, context);
}

Outcome<PspAnswer> PayplaceCardIntegration::approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept
{
  return gateway_.approveDepositByPrm(tx, transactionUuid, comment);
}

} // namespace billing::psps::payplace
