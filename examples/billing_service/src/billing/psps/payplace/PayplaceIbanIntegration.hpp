#pragma once

#include "billing/psps/payplace/PayplaceGateway.hpp"
#include "billing/psps/payplace/PayplaceIntegration.hpp"

class BillingService;

namespace billing::psps::payplace
{

/// Payplace IBAN: an invoice the player pays by bank transfer (service mtb_uah_invoice), payouts to an IBAN (mtb_uah)
/// (today's PayplaceIbanPp, docs/source-notes/payplace.md). A PRM approves the deposits the webhook held. Its webhooks are
/// PayplaceIntegration's, shared by Payplace's three providers.
class PayplaceIbanIntegration : public PayplaceIntegration
{
public:
  explicit PayplaceIbanIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's PayplacePp::requestDeposit (PayplaceGateway::requestDeposit).
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's PayplacePp::requestWithdrawal (PayplaceGateway::requestWithdrawal).
  boxpp::ServiceResult<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

  /// Today's PayplacePp::approveDepositByPrm (PayplaceGateway::approveDepositByPrm).
  boxpp::ServiceResult<PspAnswer> approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept override;

private:
  PayplaceGateway gateway_;
};

} // namespace billing::psps::payplace
