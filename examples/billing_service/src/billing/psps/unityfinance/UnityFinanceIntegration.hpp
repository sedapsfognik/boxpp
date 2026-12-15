#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/psps/PspIntegration.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::unityfinance
{

/// UnityFinance (14): deposits only, by Apple Pay or Google Pay in EUR on UnityFinance's hosted page (today's
/// UnityFinancePp; docs/source-notes/unity-finance.md). Archived in production (V1.287), ported for history
/// and reactivation. Withdrawals and PRM approvals are not supported (PspIntegration's defaults; today's
/// stubs return {}, UnityFinancePp.cpp:39-47, 446-456). Its webhook is a form signed over its `ik_` fields
/// (UnityFinanceSignature), recorded by UnityFinanceWebhooks.
class UnityFinanceIntegration : public billing::PspIntegration
{
public:
  explicit UnityFinanceIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's requestDeposit (UnityFinancePp.cpp:49-207): the requested amount in EUR plus the provider's fee,
  /// an invoice at UnityFinance, the DepositLinkGeneratedByPaymentProvider row, the Location to send the
  /// player to. A failed conversion writes DepositCurrencyConversionFailed and answers Internal
  /// DepositCurrencyConversionFailed; what today's code throws answers Internal DepositPreparationFailed
  /// without a row (the core writes it).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  /// POST /unityfinance/deposit_webhook (DepositAPI.cpp:1482-1553): the form decoded as today
  /// (decodedBodyForm), `ik_sign` checked over every received `ik_` field with the configured key.
  std::optional<BillingFailure> checkDepositSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// Today's UnityFinancePp::processDepositWebhook (UnityFinancePp.cpp:209-444): the row the notification's
  /// status records for the deposit its ik_pm_no names.
  std::optional<BillingFailure> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  billing::Billing& billing_;
};

} // namespace billing::psps::unityfinance
