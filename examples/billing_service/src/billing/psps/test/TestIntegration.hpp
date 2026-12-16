#pragma once

#include "billing/psps/PspIntegration.hpp"

class BillingService;

namespace billing::psps::test
{

/// The fake provider 6 "Test" (today's TestsPspAPI): no call to anyone; the request's flags
/// decide what it "answers". Production code: account_service funds bot accounts through it at sign-up.
/// Its callbacks come from staff on the admin server (behind its API key; nothing is signed), and
/// TestWebhooks records them.
class TestIntegration : public PspIntegration
{
public:
  explicit TestIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's prepareTestsPspDeposit (TestsPspAPI.cpp:41-142).
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's prepareTestsPspWithdrawal (TestsPspAPI.cpp:144-253), as
  /// finalizeWithdrawalApproval calls it (commitImmediately = false: its rows go with the approval).
  boxpp::ServiceResult<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  /// POST /test/deposit_webhook: the body as a TestDepositWebhook, then TestWebhooks' recordDepositCallback.
  std::optional<boxpp::ServiceError> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  /// POST /test/withdrawal_webhook: the body as a TestWithdrawalWebhook, then recordWithdrawalCallback.
  std::optional<boxpp::ServiceError> withdrawalWebhook(const boxpp::HttpRequest& request) noexcept override;

  BillingService& billing_;
};

} // namespace billing::psps::test
