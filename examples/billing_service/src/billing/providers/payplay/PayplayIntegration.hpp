#pragma once

#include "billing/providers/ProviderIntegration.hpp"

#include <memory>

namespace billing
{
class Billing;
} // namespace billing

namespace billing_api
{
class PayplayApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::providers::payplay
{

/// Payplay (provider 16, today's PayplayPp): crypto top-ups priced in USD for deposits, USDT payouts on
/// TRC20 to the player's crypto wallet, both through its private API (clients/PayplayApi.yaml, Bearer
/// token). The callbacks are PayplayWebhooks. approveWithdrawalByPrm and approveDepositByPrm are today's
/// stubs answering {}: here the defaults refuse.
/// TODO(billing): today's stubs return an empty object; nothing dispatches to them for Payplay. Today:
/// PayplayPp.cpp:68-76.
class PayplayIntegration : public billing::ProviderIntegration
{
public:
  explicit PayplayIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's PayplayPp::requestDeposit (PayplayPp.cpp:78-252).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's PayplayPp::requestWithdrawal (PayplayPp.cpp:663-825), inside the approval's transaction.
  Outcome<ProviderAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  billing::Billing& billing_;
  /// Null when billing has no Payplay settings: every payment is then refused.
  std::shared_ptr<billing_api::PayplayApiApiClient> api_;
};

} // namespace billing::providers::payplay
