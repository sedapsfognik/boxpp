#include "billing/psps/payplace/PayplaceIbanIntegration.hpp"

namespace billing::psps::payplace
{

PayplaceIbanIntegration::PayplaceIbanIntegration(billing::Billing& billing) noexcept
  : PayplaceIntegration(billing)
  , gateway_(billing, billing_api::PspId::PayplaceIban)
{
}

billing_api::PspId PayplaceIbanIntegration::psp() const noexcept
{
  return billing_api::PspId::PayplaceIban;
}

Outcome<DepositStarted> PayplaceIbanIntegration::requestDeposit(const DepositContext& context) noexcept
{
  return gateway_.requestDeposit(context);
}

Outcome<PspAnswer> PayplaceIbanIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  return gateway_.requestWithdrawal(tx, context);
}

Outcome<PspAnswer> PayplaceIbanIntegration::approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept
{
  return gateway_.approveDepositByPrm(tx, transactionUuid, comment);
}

} // namespace billing::psps::payplace
