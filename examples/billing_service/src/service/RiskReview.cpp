#include "billing/players/PlayerDirectory.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/withdrawals/ReviewCommentValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/RealIpRule.hpp"
#include "logic/withdrawals/ReviewComments.hpp"
#include "logic/withdrawals/Transitions.hpp"
#include "psps/PspIntegration.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// The Risk Manager's review (today's riskManagerReview, WithdrawalAPI.cpp:833-1058): APPROVED pays out (as PRM's
// approval), REJECTED declines, CANCELLED cancels, each with the review's envelope as the row's response. A refusal
// answers 400, a failed payout 502, a database or a service that failed 503.

boxpp::ServiceResult<PspAnswer> BillingService::riskReview(const WithdrawalRiskReview& request) noexcept
{
  // TODO(billing): today a missing action answered 400 WithdrawalInsufficientData "missing risk manager
  // action", an unknown one "invalid risk manager action", a numeric actor_tg_id a 500 (bug B14) and a
  // missing uuid 400 WithdrawalNoTransactionUuid; here boxpp refuses such a body (400, no code). Today:
  // WithdrawalAPI.cpp:75-86, 835, 869-873.
  const billing_api::RiskManagerReviewAction action = request.action();
  const std::string operation                       = billing::withdrawals::getReviewOperation(action);

  const std::optional<std::uint64_t> actorOfText = request.actorTgId() ? billing::withdrawals::getActorTgIdOfText(*request.actorTgId()) : std::nullopt;

  const std::optional<std::uint64_t> actorOfBody = actorOfText            ? actorOfText
                                                   : request.reviewedBy() ? billing::withdrawals::getTgManagerIdOfJson(*request.reviewedBy())
                                                                          : std::nullopt;

  const std::optional<std::string>& commentJson = request.commentObject() ? request.commentObject() : request.comment();

  const boxpp::ServiceResult<std::optional<ReviewComment>> parsed =
    commentJson ? billing::withdrawals::parseManagerComment(*commentJson, operation) : boxpp::ServiceResult<std::optional<ReviewComment>>::of(std::nullopt);

  if (!parsed.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(as400Or502Or503(*parsed.error));
  }

  // The comment's manager stands in for an actor the body doesn't name.
  const std::optional<std::uint64_t> actorTgId = actorOfBody ? actorOfBody : *parsed.value ? (*parsed.value)->tgManagerId() : std::nullopt;
  const ReviewComment comment                  = *parsed.value ? **parsed.value : noReviewComment();
  if (billing::withdrawals::reviewNeedsComment(action) && comment.text().empty())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      as400Or502Or503(billing::badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "comment is required for risk manager reject/cancel")));
  }

  const std::string envelope = billing::withdrawals::getReviewEnvelope(action, comment, actorTgId);

  // Today's single lane (WithdrawalAPI.cpp:262-283): APPROVED is WithdrawalApprovedByPrm, REJECTED
  // WithdrawalDeclinedByPrm, CANCELLED WithdrawalCancelledByPrm; the *ByRiskManager types are never written.
  switch (action)
  {
    case billing_api::RiskManagerReviewAction::Approved:
      return answered(approveReviewed(getStorage(), getPlayers(), getSettings(), getIntegrations(), request, envelope), as400Or502Or503);
    case billing_api::RiskManagerReviewAction::Rejected:
      return answered(rejectReviewed(getStorage(), getSettings(), request.withdrawalRequestUuid(), envelope), as400Or502Or503);
    case billing_api::RiskManagerReviewAction::Cancelled:
      return answered(cancelReviewed(getStorage(), getSettings(), request.withdrawalRequestUuid(), envelope), as400Or502Or503);
  }

  return boxpp::ServiceResult<PspAnswer>::ofError(
    as400Or502Or503(billing::badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "invalid risk manager action")));
}

PspAnswer BillingService::getTerminalReviewAnswer() noexcept
{
  // TODO(billing): today the body is {"terminal":true} itself; the endpoint's PspAnswer carries it
  // as its `answer`. Today: WithdrawalAPI.cpp:1226, 1014.
  return billing::expectValid(PspAnswerValidator::create(std::string(R"({"terminal":true})")), "PspAnswer");
}

ReviewComment BillingService::noReviewComment() noexcept
{
  return billing::expectValid(ReviewCommentValidator::create({
                                .tgManagerId = std::nullopt,
                                .text        = std::string(),
                                .canonical   = std::string(R"({"entries":[]})"),
                              }),
                              "ReviewComment");
}

boxpp::ServiceResult<PaymentTransactionData> BillingService::getLockedLatestRow(billing::BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(uuid);
  if (!latestRowLocked.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(latestRowLocked));
  }

  if (!*latestRowLocked.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }

  return boxpp::ServiceResult<PaymentTransactionData>::of(**latestRowLocked.value);
}

boxpp::ServiceResult<PspAnswer> BillingService::approveReviewed(const billing::BillingStorage& storage,
                                                                const billing::PlayerDirectory& players,
                                                                const BillingSettings& settings,
                                                                const billing::PspIntegrations& integrations,
                                                                const WithdrawalRiskReview& request,
                                                                const std::string& envelope) noexcept
{
  if (const std::optional<boxpp::ServiceError> noIp = billing::withdrawals::checkRealIp(settings, request.customerIp()))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*noIp);
  }

  const boxpp::Uuid& withdrawalRequestUuid = request.withdrawalRequestUuid();

  // TODO(billing): review — changed from today: the original request and its stored data were checked
  // before the payment was locked and the transition checked; here after (only which 400 comes first
  // differs). Today: WithdrawalAPI.cpp:914-934.
  const boxpp::ServiceResult<PspAnswer> paid = storage.write<PspAnswer>(
    [&players, &settings, &integrations, &request, &withdrawalRequestUuid, &envelope](billing::BillingTx& tx) -> boxpp::ServiceResult<PspAnswer>
    {
      const boxpp::ServiceResult<PaymentTransactionData> lockedLatestRow = getLockedLatestRow(tx, withdrawalRequestUuid);
      if (!lockedLatestRow.ok())
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(*lockedLatestRow.error);
      }

      return approveLocked(
        tx, players, settings, integrations, *lockedLatestRow.value, envelope, request.failFundsConversion(), request.failWithdrawalPreparation());
    });

  return paid;
}

boxpp::ServiceResult<PspAnswer> BillingService::rejectReviewed(const billing::BillingStorage& storage,
                                                               const BillingSettings& settings,
                                                               const boxpp::Uuid& uuid,
                                                               const std::string& envelope) noexcept
{
  const boxpp::ServiceResult<PaymentTransactionData> declined = storage.write<PaymentTransactionData>(
    [&settings, &uuid, &envelope](billing::BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> lockedLatestRow = getLockedLatestRow(tx, uuid);
      if (!lockedLatestRow.ok())
      {
        return lockedLatestRow;
      }

      if (const std::optional<boxpp::ServiceError> refused =
            billing::withdrawals::checkTransition(billing_api::TransactionType::WithdrawalDeclinedByPrm, *lockedLatestRow.value))
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(*refused);
      }

      return recordDecline(tx, settings, *lockedLatestRow.value, billing_api::UpdateBalanceReason::WithdrawalDeclineByPrm, envelope);
    });

  if (!declined.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*declined.error);
  }

  // TODO(account_service): today the reject e-mails the player (template WithdrawalDecline, the comment's
  // text as `comment`); account_service must send it on the WithdrawalDeclinedByPrm row's event. Today:
  // WithdrawalAPI.cpp:1233, 3017-3043.
  return boxpp::ServiceResult<PspAnswer>::of(getTerminalReviewAnswer());
}

boxpp::ServiceResult<PspAnswer> BillingService::cancelReviewed(const billing::BillingStorage& storage,
                                                               const BillingSettings& settings,
                                                               const boxpp::Uuid& uuid,
                                                               const std::string& envelope) noexcept
{
  const boxpp::ServiceResult<PaymentTransactionData> cancelled = storage.write<PaymentTransactionData>(
    [&settings, &uuid, &envelope](billing::BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> lockedLatestRow = getLockedLatestRow(tx, uuid);
      if (!lockedLatestRow.ok())
      {
        return lockedLatestRow;
      }

      const boxpp::StorageResult<std::optional<PaymentTransactionData>> original =
        tx.getFirstRowOfType(uuid, billing_api::TransactionType::WithdrawalRequestedByPlayer);

      if (!original.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(original));
      }

      if (!*original.value)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      return cancelWithdrawal(tx,
                              settings,
                              (*original.value)->id(),
                              billing_api::TransactionType::WithdrawalCancelledByPrm,
                              billing_api::UpdateBalanceReason::WithdrawalCancelByPrm,
                              envelope);
    });

  if (!cancelled.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*cancelled.error);
  }

  return boxpp::ServiceResult<PspAnswer>::of(getTerminalReviewAnswer());
}
