#pragma once

#include "billing/psps/PspIntegration.hpp"
#include "billing/psps/payplace/PayplaceGateway.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::payplace
{

/// Payplace a card on Payplace's hosted page, held first (delayed_charge, tokenize) and captured or voided by
/// chron/payplace_preauth (service payment_card_uah_hpp), payouts to a Mastercard (payment_card_uah) (today's PayplaceCardPp,
/// docs/source-notes/payplace.md). A PRM approves the deposits the webhook or the job held.
/// TODO(billing): provider 19 is archived (V1.339) yet every path of it runs, as today.
class PayplaceCardIntegration : public billing::PspIntegration
{
public:
  explicit PayplaceCardIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's PayplacePp::requestDeposit (PayplaceGateway::requestDeposit).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's PayplacePp::requestWithdrawal (PayplaceGateway::requestWithdrawal).
  Outcome<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

  /// Today's PayplacePp::approveDepositByPrm (PayplaceGateway::approveDepositByPrm).
  Outcome<PspAnswer> approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept override;

private:
  PayplaceGateway gateway_;
};

} // namespace billing::psps::payplace
