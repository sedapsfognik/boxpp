#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/providers/ProviderIntegration.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/ProviderAnswer.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"
#include "generated/cpp/models/core/WithdrawalContext.hpp"

#include <memory>

namespace billing
{
class Billing;
} // namespace billing

namespace billing_api
{
class InterkassaApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::providers::interkassa
{

/// Interkassa (5): card deposits in UAH through SCI ("Nova", the `ua` checkout) and card payouts through the
/// withdraw API (today's InterkassaP2PPp; docs/source-notes/interkassa.md). Inactive and archived in
/// production (V1.284), ported for history and reactivation. No withdrawal webhook: the payout is decided at
/// once (POST, then GET by paymentNo); the status poller that would settle it was never started today
/// (InterkassaWithdrawalPoller). Its deposit webhook: InterkassaWebhooks.
class InterkassaIntegration : public billing::ProviderIntegration
{
public:
  explicit InterkassaIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's requestDeposit (InterkassaP2PPp.cpp:61-220): the requested amount in UAH plus the fee, rounded up
  /// to whole hryvnias, a payment form from SCI, the DepositLinkGeneratedByPaymentProvider row, the form's
  /// action. A failed conversion writes DepositCurrencyConversionFailed and answers Internal
  /// DepositCurrencyConversionFailed; what today's code throws answers Internal DepositPreparationFailed
  /// without a row (the core writes it).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's requestWithdrawal (InterkassaP2PPp.cpp:408-608), inside the approval's transaction: the payout
  /// POST, the GET by paymentNo that always follows, and today's decision (payoutDecision). Accepted: the
  /// WithdrawalRequestApprovedByPaymentProvider row (no balance effect; the money stays pending) and
  /// {"withdrawal_info": <the GET's answer>}. Declined: ProviderFailed "interkassa responded: …", which rolls
  /// the approval back, as today.
  Outcome<ProviderAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  billing::Billing& billing_;
  std::shared_ptr<billing_api::InterkassaApiApiClient> withdrawApi_;
};

} // namespace billing::providers::interkassa
