#pragma once

#include "billing/psps/fourbill/FourBillGateway.hpp"
#include "billing/psps/fourbill/FourBillIntegration.hpp"

#include <memory>

class BillingService;

namespace billing::psps::fourbill
{

/// 4bill's Pix (Brazil) method, provider FourBillPix (today's FourBillPixPp). Both 4bill methods share their flows
/// (FourBillDeposits, FourBillPayouts, and the webhooks of FourBillIntegration); this one is its settings block
/// and its rules.
class FourBillPixIntegration : public FourBillIntegration
{
public:
  explicit FourBillPixIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;
  boxpp::ServiceResult<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  BillingService& billing_;
  /// nullptr when billing has no 4bill settings: every payment is refused.
  std::shared_ptr<FourBillGateway> gateway_;
};

} // namespace billing::psps::fourbill
