#include "billing/withdrawals/RefusedHold.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <optional>

#include <boxpp/service/databases/SqlTransaction.hpp>

// What billing does when the ledger refuses one of its at-least-once postings (boxpp's outbox calls it in the
// transaction that records the refusal): a refused withdrawal hold is closed. Delivering the postings and the
// events, and retrying them, is boxpp's (docs/proposals/OUTBOX.md).

std::optional<boxpp::ServiceError>
BillingService::onRefused(boxpp::SqlTransaction& tx, const boxpp::OutboxCallData& call, const boxpp::Delivery& refusal) noexcept
{
  billing::BillingTx inside = storage_.inside(tx);
  return billing::withdrawals::closeRefusedHold(inside, settings(), call, refusal);
}
