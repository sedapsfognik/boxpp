#pragma once

#include "billing/providers/ProviderIntegration.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::test
{

/// The fake provider 6 "Test" (today's TestsPaymentProviderAPI): no call to anyone; the request's flags
/// decide what it "answers". Production code: account_service funds bot accounts through it at sign-up.
/// Its callbacks are TestWebhooks.
class TestIntegration : public ProviderIntegration
{
public:
  explicit TestIntegration(Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's prepareTestsPaymentProviderDeposit (TestsPaymentProviderAPI.cpp:41-142).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's prepareTestsPaymentProviderWithdrawal (TestsPaymentProviderAPI.cpp:144-253), as
  /// finalizeWithdrawalApproval calls it (commitImmediately = false: its rows go with the approval).
  Outcome<ProviderAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  Billing& billing_;
};

} // namespace billing::providers::test
