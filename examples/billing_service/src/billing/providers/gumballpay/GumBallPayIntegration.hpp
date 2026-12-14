#pragma once

#include "billing/providers/ProviderIntegration.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::gumballpay
{

/// GumBallPay: card deposits through a Paynet API v2 hosted sale form (today's GumBallPayPp,
/// docs/source-notes/gumballpay.md). Deposits only; the rest is ProviderIntegration's refusal, as today's
/// empty answers.
///
/// TODO(billing): today a GumBallPay deposit is never completed nor expired (bug #1): no callback is asked
/// for (server_callback_url is commented out, GumBallPayPp.cpp:168), no webhook route exists, and the status
/// poller is never started (its call was removed in 67625019). Its logic is ported, unscheduled
/// (GumBallPayPoller); kept so.
/// TODO(billing): GumBallPay is archived (V1.177) but nothing refuses its deposits (bug #14); kept.
class GumBallPayIntegration : public billing::ProviderIntegration
{
public:
  explicit GumBallPayIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's requestDeposit (GumBallPayPp.cpp:57-257): the player's personal data and the amount in the base
  /// currency as a sale form; Paynet answers the page to send the player to.
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  billing::Billing& billing_;
};

} // namespace billing::providers::gumballpay
