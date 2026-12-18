#pragma once

#include "psps/fourbill/FourBillGateway.hpp"
#include "psps/fourbill/FourBillIntegration.hpp"

#include <memory>

class BillingService;

namespace billing::psps::fourbill
{

/// 4bill's Mercado Pago (Argentina) method, provider FourBillMercadoPago (today's FourBillMercadoPagoPp). Both 4bill methods share their flows
/// (FourBillDeposits, FourBillPayouts, and the webhooks of FourBillIntegration); this one is its settings block
/// and its rules.
class FourBillMercadoPagoIntegration : public FourBillIntegration
{
public:
  explicit FourBillMercadoPagoIntegration(BillingService& billing) noexcept;

  billing_api::PspId getPsp() const noexcept override;
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;
  boxpp::ServiceResult<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  BillingService& billing_;
  /// nullptr when billing has no 4bill settings: every payment is refused.
  std::shared_ptr<FourBillGateway> gateway_;
};

} // namespace billing::psps::fourbill
