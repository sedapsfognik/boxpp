#include "generated/cpp/enums/PostingResult.hpp"
#include "generated/cpp/enums/PostingResultConversions.hpp"
#include "generated/cpp/models/rmq/EntryPostedValidator.hpp"
#include "generated/cpp/types/IdempotencyKey.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <spdlog/spdlog.h>

// Payments: deposits, withdrawals, debts and confiscations (src/logic/operations/payments/), over
// HTTP as one Receipt per item, and the RabbitMQ payment events, the twins of POST /deposit/approve
// and /withdrawal/pay: the same operation and the same idempotency key (transaction + state), so a
// payment that arrives both as a webhook and as an event is one journal entry.

Receipt LedgerService::debtWrittenOff(const DebtWrittenOff& request) noexcept
{
  return receiptOfPosting(ledger::operations::debt::writtenOff(request));
}

Receipt LedgerService::depositApproved(const DepositApproved& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::approved(request));
}

Receipt LedgerService::depositChargedBack(const DepositChargedBack& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::chargedBack(request));
}

Receipt LedgerService::depositHeld(const DepositHeld& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::held(request));
}

Receipt LedgerService::depositRefunded(const DepositRefunded& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::refunded(request));
}

Receipt LedgerService::depositReleased(const DepositReleased& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::released(request));
}

Receipt LedgerService::fundsConfiscated(const FundsConfiscated& request) noexcept
{
  return receiptOfPosting(ledger::operations::funds::confiscated(request));
}

Receipt LedgerService::withdrawalPaid(const WithdrawalPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::withdrawal::paid(request));
}

Receipt LedgerService::withdrawalRequested(const WithdrawalRequested& request) noexcept
{
  return receiptOfPosting(ledger::operations::withdrawal::requested(request));
}

Receipt LedgerService::withdrawalReturned(const WithdrawalReturned& request) noexcept
{
  return receiptOfPosting(ledger::operations::withdrawal::returned(request));
}

Receipt LedgerService::withdrawalWithheld(const WithdrawalWithheld& request) noexcept
{
  return receiptOfPosting(ledger::operations::withdrawal::withheld(request));
}

boxpp::ServiceResult<EntryPosted> LedgerService::depositApprovedEvent(const DepositApproved& event) noexcept
{
  return entryPostedOf(engine().post(ledger::operations::deposit::approved(event)), event.transaction_id().value() + ":deposit_approved");
}

boxpp::ServiceResult<EntryPosted> LedgerService::withdrawalPaidEvent(const WithdrawalPaid& event) noexcept
{
  return entryPostedOf(engine().post(ledger::operations::withdrawal::paid(event)), event.transaction_id().value() + ":withdrawal_paid");
}

boxpp::ServiceResult<EntryPosted> LedgerService::entryPostedOf(const PostingOutcome& outcome, const std::string& idempotencyKey) noexcept
{
  const std::string why = ledger_api::toStringStd(outcome.result()) + ": " + refusalText(outcome);
  switch (outcome.result())
  {
    case ledger_api::PostingResult::Posted:
    case ledger_api::PostingResult::AlreadyPosted:
    {
      const std::optional<ledger_api::IdempotencyKey> key = ledger_api::IdempotencyKey::create(idempotencyKey).value;
      if (!key)
      {
        return boxpp::ServiceResult<EntryPosted>::ofError(boxpp::internal("idempotency key refused: " + why));
      }

      return boxpp::ServiceResult<EntryPosted>::of(EntryPostedValidator::create({
        .journal_entry_id = outcome.journal_entry_id(),
        .result           = outcome.result(),
        .idempotency_key  = *key,
      }));
    }
    case ledger_api::PostingResult::Unavailable:
    case ledger_api::PostingResult::RetryTransaction:
      return boxpp::ServiceResult<EntryPosted>::ofError(boxpp::unavailable(why));
    default:
      spdlog::error("[ledger] payment event {} refused: {}", idempotencyKey, why);
      return boxpp::ServiceResult<EntryPosted>::ofError(boxpp::conflict(why));
  }
}
