#pragma once

#include "billing/providers/ProviderIntegration.hpp"
#include "billing/providers/payplace/PayplaceGateway.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::payplace
{

/// Payplace IBAN: an invoice the player pays by bank transfer (service mtb_uah_invoice), payouts to an IBAN (mtb_uah)
/// (today's PayplaceIbanPp, docs/source-notes/payplace.md). A PRM approves the deposits the webhook held.
class PayplaceIbanIntegration : public billing::ProviderIntegration
{
public:
  explicit PayplaceIbanIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's PayplacePp::requestDeposit (PayplaceGateway::requestDeposit).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's PayplacePp::requestWithdrawal (PayplaceGateway::requestWithdrawal).
  Outcome<ProviderAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

  /// Today's PayplacePp::approveDepositByPrm (PayplaceGateway::approveDepositByPrm).
  Outcome<ProviderAnswer> approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept override;

private:
  PayplaceGateway gateway_;
};

} // namespace billing::providers::payplace
