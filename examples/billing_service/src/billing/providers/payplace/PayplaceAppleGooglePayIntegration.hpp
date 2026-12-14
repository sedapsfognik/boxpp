#pragma once

#include "billing/providers/ProviderIntegration.hpp"
#include "billing/providers/payplace/PayplaceGateway.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::payplace
{

/// Payplace Apple Pay or Google Pay on Payplace's hosted page, charged at once (applepay_uah_hpp or googlepay_uah_hpp by
/// the player's platform), on the card's commerce account (today's PayplaceAppleGooglePayPp, docs/source-notes/payplace.md).
/// Deposits only: no payout and no PRM approval, ProviderIntegration's refusals (WithdrawalAPI.cpp:1466,1518,
/// DepositAPI.cpp:1957-1960).
class PayplaceAppleGooglePayIntegration : public billing::ProviderIntegration
{
public:
  explicit PayplaceAppleGooglePayIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's PayplacePp::requestDeposit (PayplaceGateway::requestDeposit).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  PayplaceGateway gateway_;
};

} // namespace billing::providers::payplace
