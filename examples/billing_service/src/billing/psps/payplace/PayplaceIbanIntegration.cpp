#include "billing/psps/payplace/PayplaceIbanIntegration.hpp"

namespace billing::psps::payplace
{

PayplaceIbanIntegration::PayplaceIbanIntegration(BillingService& billing) noexcept
  : PayplaceIntegration(billing)
  , gateway_(billing, billing_api::PspId::PayplaceIban)
{
}

billing_api::PspId PayplaceIbanIntegration::psp() const noexcept
{
  return billing_api::PspId::PayplaceIban;
}

boxpp::ServiceResult<DepositStarted> PayplaceIbanIntegration::requestDeposit(const DepositContext& context) noexcept
{
  return gateway_.requestDeposit(context);
}

boxpp::ServiceResult<PspAnswer> PayplaceIbanIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  return gateway_.requestWithdrawal(tx, context);
}

boxpp::ServiceResult<PspAnswer>
PayplaceIbanIntegration::approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept
{
  return gateway_.approveDepositByPrm(tx, transactionUuid, comment);
}

} // namespace billing::psps::payplace
