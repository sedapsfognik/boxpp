#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/providers/ProviderIntegration.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::unityfinance
{

/// UnityFinance (14): deposits only, by Apple Pay or Google Pay in EUR on UnityFinance's hosted page (today's
/// UnityFinancePp; docs/source-notes/unity-finance.md). Archived in production (V1.287), ported for history
/// and reactivation. Withdrawals and PRM approvals are not supported (ProviderIntegration's defaults; today's
/// stubs return {}, UnityFinancePp.cpp:39-47, 446-456). Its webhook: UnityFinanceWebhooks.
class UnityFinanceIntegration : public billing::ProviderIntegration
{
public:
  explicit UnityFinanceIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's requestDeposit (UnityFinancePp.cpp:49-207): the requested amount in EUR plus the provider's fee,
  /// an invoice at UnityFinance, the DepositLinkGeneratedByPaymentProvider row, the Location to send the
  /// player to. A failed conversion writes DepositCurrencyConversionFailed and answers Internal
  /// DepositCurrencyConversionFailed; what today's code throws answers Internal DepositPreparationFailed
  /// without a row (the core writes it).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  billing::Billing& billing_;
};

} // namespace billing::providers::unityfinance
