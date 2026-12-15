#include "billing/withdrawals/RiskReview.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/withdrawals/ApproveWithdrawal.hpp"
#include "billing/withdrawals/CancelWithdrawal.hpp"
#include "billing/withdrawals/DeclineWithdrawal.hpp"
#include "billing/withdrawals/RealIpRule.hpp"
#include "billing/withdrawals/ReviewComments.hpp"
#include "billing/withdrawals/Transitions.hpp"
#include "generated/cpp/models/ProviderAnswerValidator.hpp"
#include "generated/cpp/models/withdrawals/ReviewCommentValidator.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace billing::withdrawals
{

namespace
{

ProviderAnswer terminalAnswer() noexcept
{
  // TODO(billing): today the body is {"terminal":true} itself; the endpoint's ProviderAnswer carries it
  // as its `answer`. Today: WithdrawalAPI.cpp:1226, 1014.
  return expectValid(ProviderAnswerValidator::create(std::string(R"({"terminal":true})")), "ProviderAnswer");
}

ReviewComment noComment() noexcept
{
  return expectValid(ReviewCommentValidator::create(ReviewComment::Fields{
                       .tg_manager_id = std::nullopt,
                       .text          = std::string(),
                       .canonical     = std::string(R"({"entries":[]})"),
                     }),
                     "ReviewComment");
}

// The locked latest row of the uuid, or 400 "transaction not found".
Outcome<PaymentTransactionData> lockedLatest(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, uuid);
  if (!latest.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*latest.failure);
  }
  if (!*latest.value)
  {
    return Outcome<PaymentTransactionData>::fail(
      badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }
  return Outcome<PaymentTransactionData>::of(**latest.value);
}

Outcome<ProviderAnswer> approve(const Billing& billing, const WithdrawalRiskReview& request, const std::string& envelope) noexcept
{
  if (const std::optional<BillingFailure> noIp = checkRealIp(billing.settings(), request.customer_ip()))
  {
    return Outcome<ProviderAnswer>::fail(*noIp);
  }
  const boxpp::Uuid& uuid = request.withdrawal_request_uuid();
  // TODO(billing): review — changed from today: the original request and its stored data were checked
  // before the payment was locked and the transition checked; here after (only which 400 comes first
  // differs). Today: WithdrawalAPI.cpp:914-934.
  const Outcome<ProviderAnswer> paid = billing.storage().write<ProviderAnswer>(
    [&billing, &request, &uuid, &envelope](BillingTx& tx) -> Outcome<ProviderAnswer>
    {
      const Outcome<PaymentTransactionData> latest = lockedLatest(tx, uuid);
      if (!latest.ok())
      {
        return Outcome<ProviderAnswer>::fail(*latest.failure);
      }
      return approveLocked(tx, billing, *latest.value, envelope, request.fail_funds_conversion(), request.fail_withdrawal_preparation());
    });
  if (paid.ok())
  {
    ledger::deliverFor(billing.storage(), billing.ledger(), uuid);
  }
  return paid;
}

Outcome<ProviderAnswer> reject(const Billing& billing, const boxpp::Uuid& uuid, const std::string& envelope) noexcept
{
  const Outcome<PaymentTransactionData> declined = billing.storage().write<PaymentTransactionData>(
    [&billing, &uuid, &envelope](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      const Outcome<PaymentTransactionData> latest = lockedLatest(tx, uuid);
      if (!latest.ok())
      {
        return latest;
      }
      if (const std::optional<BillingFailure> refused = checkTransition(billing_api::TransactionType::WithdrawalDeclinedByPrm, *latest.value))
      {
        return Outcome<PaymentTransactionData>::fail(*refused);
      }
      return recordDecline(tx, billing.settings(), *latest.value, billing_api::UpdateBalanceReason::WithdrawalDeclineByPrm, envelope);
    });
  if (!declined.ok())
  {
    return Outcome<ProviderAnswer>::fail(*declined.failure);
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), uuid);
  // TODO(account_service): today the reject e-mails the player (template WithdrawalDecline, the comment's
  // text as `comment`); account_service must send it on the WithdrawalDeclinedByPrm row's event. Today:
  // WithdrawalAPI.cpp:1233, 3017-3043.
  return Outcome<ProviderAnswer>::of(terminalAnswer());
}

Outcome<ProviderAnswer> cancel(const Billing& billing, const boxpp::Uuid& uuid, const std::string& envelope) noexcept
{
  const Outcome<PaymentTransactionData> cancelled = billing.storage().write<PaymentTransactionData>(
    [&billing, &uuid, &envelope](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      const Outcome<PaymentTransactionData> latest = lockedLatest(tx, uuid);
      if (!latest.ok())
      {
        return latest;
      }
      const Outcome<std::optional<PaymentTransactionData>> original =
        storage::firstRowOfType(tx, uuid, billing_api::TransactionType::WithdrawalRequestedByPlayer);
      if (!original.ok())
      {
        return Outcome<PaymentTransactionData>::fail(*original.failure);
      }
      if (!*original.value)
      {
        return Outcome<PaymentTransactionData>::fail(
          badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }
      return cancelWithdrawal(tx,
                              billing.settings(),
                              (*original.value)->id(),
                              billing_api::TransactionType::WithdrawalCancelledByPrm,
                              billing_api::UpdateBalanceReason::WithdrawalCancelByPrm,
                              envelope);
    });
  if (!cancelled.ok())
  {
    return Outcome<ProviderAnswer>::fail(*cancelled.failure);
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), uuid);
  return Outcome<ProviderAnswer>::of(terminalAnswer());
}

} // namespace

Outcome<ProviderAnswer> reviewWithdrawal(const Billing& billing, const WithdrawalRiskReview& request) noexcept
{
  // TODO(billing): today a missing action answered 400 WithdrawalInsufficientData "missing risk manager
  // action", an unknown one "invalid risk manager action", a numeric actor_tg_id a 500 (bug B14) and a
  // missing uuid 400 WithdrawalNoTransactionUuid; here boxpp refuses such a body (400, no code). Today:
  // WithdrawalAPI.cpp:75-86, 835, 869-873.
  const billing_api::RiskManagerReviewAction action = request.action();
  const std::string operation                       = reviewOperation(action);

  const std::optional<std::uint64_t> actorOfText = request.actor_tg_id() ? actorTgIdOfText(*request.actor_tg_id()) : std::nullopt;
  const std::optional<std::uint64_t> actorOfBody = actorOfText ? actorOfText : request.reviewed_by() ? tgManagerIdOfJson(*request.reviewed_by()) : std::nullopt;
  const std::optional<std::string>& commentJson  = request.comment_object() ? request.comment_object() : request.comment();
  const Outcome<std::optional<ReviewComment>> parsed =
    commentJson ? parseManagerComment(*commentJson, operation) : Outcome<std::optional<ReviewComment>>::of(std::nullopt);
  if (!parsed.ok())
  {
    return Outcome<ProviderAnswer>::fail(*parsed.failure);
  }
  // The comment's manager stands in for an actor the body doesn't name.
  const std::optional<std::uint64_t> actorTgId = actorOfBody ? actorOfBody : *parsed.value ? (*parsed.value)->tg_manager_id() : std::nullopt;
  const ReviewComment comment                  = *parsed.value ? **parsed.value : noComment();
  if (reviewNeedsComment(action) && comment.text().empty())
  {
    return Outcome<ProviderAnswer>::fail(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "comment is required for risk manager reject/cancel"));
  }
  const std::string envelope = reviewEnvelope(action, comment, actorTgId);

  // Today's single lane (WithdrawalAPI.cpp:262-283): APPROVED is WithdrawalApprovedByPrm, REJECTED
  // WithdrawalDeclinedByPrm, CANCELLED WithdrawalCancelledByPrm; the *ByRiskManager types are never written.
  switch (action)
  {
    case billing_api::RiskManagerReviewAction::APPROVED:
      return approve(billing, request, envelope);
    case billing_api::RiskManagerReviewAction::REJECTED:
      return reject(billing, request.withdrawal_request_uuid(), envelope);
    case billing_api::RiskManagerReviewAction::CANCELLED:
      return cancel(billing, request.withdrawal_request_uuid(), envelope);
  }
  return Outcome<ProviderAnswer>::fail(badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "invalid risk manager action"));
}

} // namespace billing::withdrawals
