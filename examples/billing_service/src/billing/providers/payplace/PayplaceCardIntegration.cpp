#include "billing/providers/payplace/PayplaceCardIntegration.hpp"

namespace billing::providers::payplace
{

PayplaceCardIntegration::PayplaceCardIntegration(billing::Billing& billing) noexcept : gateway_(billing, billing_api::PspId::PayplaceCard)
{
}

billing_api::PspId PayplaceCardIntegration::provider() const noexcept
{
  return billing_api::PspId::PayplaceCard;
}

Outcome<DepositStarted> PayplaceCardIntegration::requestDeposit(const DepositContext& context) noexcept
{
  return gateway_.requestDeposit(context);
}

Outcome<ProviderAnswer> PayplaceCardIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  return gateway_.requestWithdrawal(tx, context);
}

Outcome<ProviderAnswer> PayplaceCardIntegration::approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept
{
  return gateway_.approveDepositByPrm(tx, transactionUuid, comment);
}

} // namespace billing::providers::payplace
