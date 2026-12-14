#include "billing/providers/payplace/PayplaceIbanIntegration.hpp"

namespace billing::providers::payplace
{

PayplaceIbanIntegration::PayplaceIbanIntegration(billing::Billing& billing) noexcept : gateway_(billing, billing_api::PspId::PayplaceIban)
{
}

billing_api::PspId PayplaceIbanIntegration::provider() const noexcept
{
  return billing_api::PspId::PayplaceIban;
}

Outcome<DepositStarted> PayplaceIbanIntegration::requestDeposit(const DepositContext& context) noexcept
{
  return gateway_.requestDeposit(context);
}

Outcome<ProviderAnswer> PayplaceIbanIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  return gateway_.requestWithdrawal(tx, context);
}

Outcome<ProviderAnswer> PayplaceIbanIntegration::approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept
{
  return gateway_.approveDepositByPrm(tx, transactionUuid, comment);
}

} // namespace billing::providers::payplace
