#pragma once

#include "billing/psps/PspIntegration.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/PspAnswer.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"
#include "generated/cpp/models/core/WithdrawalContext.hpp"

#include <memory>

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing_api
{
class InterkassaApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::psps::interkassa
{

/// Interkassa (5): card deposits in UAH through SCI ("Nova", the `ua` checkout) and card payouts through the
/// withdraw API (today's InterkassaP2PPp; docs/source-notes/interkassa.md). Inactive and archived in
/// production (V1.284), ported for history and reactivation. No withdrawal webhook: the payout is decided at
/// once (POST, then GET by paymentNo); the status poller that would settle it was never started today
/// (InterkassaWithdrawalPoller). Its deposit webhook is a form signed with the secret key over every field
/// (InterkassaSignature), recorded by InterkassaWebhooks.
class InterkassaIntegration : public billing::PspIntegration
{
public:
  explicit InterkassaIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's requestDeposit (InterkassaP2PPp.cpp:61-220): the requested amount in UAH plus the fee, rounded up
  /// to whole hryvnias, a payment form from SCI, the DepositLinkGeneratedByPaymentProvider row, the form's
  /// action. A failed conversion writes DepositCurrencyConversionFailed and answers Internal
  /// DepositCurrencyConversionFailed; what today's code throws answers Internal DepositPreparationFailed
  /// without a row (the core writes it).
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's requestWithdrawal (InterkassaP2PPp.cpp:408-608), inside the approval's transaction: the payout
  /// POST, the GET by paymentNo that always follows, and today's decision (payoutDecision). Accepted: the
  /// WithdrawalRequestApprovedByPaymentProvider row (no balance effect; the money stays pending) and
  /// {"withdrawal_info": <the GET's answer>}. Declined: BadGateway "interkassa responded: …", which rolls
  /// the approval back, as today.
  boxpp::ServiceResult<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  /// POST /interkassa/deposit_webhook (today's DepositAPI.cpp:1243-1314, InterkassaP2PPp.cpp:222-240): the
  /// form decoded as today (decodedBodyForm), its `ik_sign` checked over every received field.
  std::optional<boxpp::ServiceError> checkDepositSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// Today's InterkassaP2PPp::processDepositWebhook: the form's notification, the row for the deposit its
  /// ik_pm_no names.
  std::optional<boxpp::ServiceError> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  BillingService& billing_;
  std::shared_ptr<billing_api::InterkassaApiApiClient> withdrawApi_;
};

} // namespace billing::psps::interkassa
