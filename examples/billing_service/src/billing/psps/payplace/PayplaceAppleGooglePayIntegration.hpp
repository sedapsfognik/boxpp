#pragma once

#include "billing/psps/payplace/PayplaceGateway.hpp"
#include "billing/psps/payplace/PayplaceIntegration.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::payplace
{

/// Payplace Apple Pay or Google Pay on Payplace's hosted page, charged at once (applepay_uah_hpp or googlepay_uah_hpp by
/// the player's platform), on the card's commerce account (today's PayplaceAppleGooglePayPp, docs/source-notes/payplace.md).
/// Deposits only: no payout and no PRM approval, PspIntegration's refusals (WithdrawalAPI.cpp:1466,1518,
/// DepositAPI.cpp:1957-1960). Its deposit webhook is PayplaceIntegration's, shared by Payplace's three providers.
class PayplaceAppleGooglePayIntegration : public PayplaceIntegration
{
public:
  explicit PayplaceAppleGooglePayIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's PayplacePp::requestDeposit (PayplaceGateway::requestDeposit).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  PayplaceGateway gateway_;
};

} // namespace billing::psps::payplace
