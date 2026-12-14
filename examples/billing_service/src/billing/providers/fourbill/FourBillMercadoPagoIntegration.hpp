#pragma once

#include "billing/providers/ProviderIntegration.hpp"
#include "billing/providers/fourbill/FourBillGateway.hpp"

#include <memory>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::fourbill
{

/// 4bill's Mercado Pago (Argentina) method, provider FourBillMercadoPago (today's FourBillMercadoPagoPp). Both 4bill methods share their flows
/// (FourBillDeposits, FourBillPayouts, the webhooks); this one is its settings block and its rules.
class FourBillMercadoPagoIntegration : public billing::ProviderIntegration
{
public:
  explicit FourBillMercadoPagoIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;
  Outcome<ProviderAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  billing::Billing& billing_;
  /// nullptr when billing has no 4bill settings: every payment is refused.
  std::shared_ptr<FourBillGateway> gateway_;
};

} // namespace billing::providers::fourbill
