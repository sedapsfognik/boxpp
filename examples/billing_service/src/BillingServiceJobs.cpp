#include "BillingService.hpp"
#include "billing/psps/payplace/PayplacePreauth.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/RefusedHold.hpp"

#include <optional>

#include <boxpp/service/databases/SqlTransaction.hpp>

// The chron job (Payplace's card holds: a failure is the job's error, logged; the job stays scheduled) and
// what billing does when the ledger refuses one of its at-least-once postings. Delivering the postings and
// the events, and retrying them, is boxpp's (docs/proposals/OUTBOX.md).

boxpp::ServiceResult<void> BillingService::payplacePreauth() noexcept
{
  const std::optional<boxpp::ServiceError> failed = billing::psps::payplace::runPreauth(*this);
  return failed ? boxpp::ServiceResult<void>::ofError(*failed) : boxpp::ServiceResult<void>::of();
}

std::optional<boxpp::ServiceError>
BillingService::onRefused(boxpp::SqlTransaction& tx, const boxpp::OutboxCallData& call, const boxpp::Delivery& refusal) noexcept
{
  billing::BillingTx inside = storage_.inside(tx);
  return billing::withdrawals::closeRefusedHold(inside, settings(), call, refusal);
}
