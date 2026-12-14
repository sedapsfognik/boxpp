#include "ledger/reconcile/DefaultReconcileOptions.hpp"

#include "ReconcileOptionsValidator.hpp"
#include "generated/cpp/types/ReconcileBatch.hpp"
#include "ledger/core/ExpectValid.hpp"

namespace ledger
{

ReconcileOptions defaultReconcileOptions() noexcept
{
  return expectValid(ReconcileOptionsValidator::create({
                       .save_checkpoints      = true,
                       .journal_entries_after = 0,
                       .batch                 = expectValid(ledger_api::ReconcileBatch::create(1000), "a reconciliation batch of 1000"),
                     }),
                     "the default reconciliation");
}

} // namespace ledger
