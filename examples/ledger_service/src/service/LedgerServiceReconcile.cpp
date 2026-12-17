#include "generated/cpp/models/core/ReconcileOptionsValidator.hpp"
#include "generated/cpp/models/core/ReconcileReport.hpp"
#include "generated/cpp/models/core/Violation.hpp"
#include "generated/cpp/models/settings/LedgerSettings.hpp"
#include "logic/core/ExpectValid.hpp"
#include "service/LedgerService.hpp"
#include "service/reconcile/IsClean.hpp"
#include "service/reconcile/Reconciler.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <spdlog/spdlog.h>

// The chron job `chron/reconcile` (every minute, and once at startup): re-checks the ledger's
// invariants I1-I11 — postings contiguous and summing to each balance, every entry balanced, money
// conserved per currency, rake points equal to the rake, … — incrementally from each account's last
// verified checkpoint. Journal entries are append-only, so a run checks those after the last one a
// clean run verified (verifiedThrough_), less an overlap for postings that were still committing
// with lower ids; the first run after a start checks them all. A violation means something wrote
// around the engine: it is logged, never "fixed". A database that can't be read fails the run.

namespace
{

// The first 20 violations of a run that found any, and why it stopped if it did.
void logFindings(const ReconcileReport& report) noexcept
{
  std::uint64_t shown = 0;
  for (const Violation& violation : report.violations())
  {
    if (shown == 20)
    {
      break;
    }

    ++shown;
    spdlog::error("[ledger] {} violated on #{}: {}", violation.invariant().value(), violation.subject(), violation.message().value());
  }

  if (report.error())
  {
    spdlog::error("[ledger] reconciliation stopped: {}", report.error()->value());
  }
}

} // namespace

boxpp::ServiceResult<void> LedgerService::reconcile() noexcept
{
  // Journal entries reconcile_overlap behind the last one a clean run checked are checked again: an
  // entry gets its id when its posting starts, so one with a lower id can commit after a higher one.
  // Only this job touches verifiedThrough_, and a chron job never overlaps itself.
  const LedgerSettings& ledgerSettings = settings();
  const std::uint64_t overlap          = ledgerSettings.reconcile_overlap();
  const std::uint64_t verified         = verifiedThrough_.load();
  const ReconcileOptions::Fields options{
    .save_checkpoints      = true,
    .journal_entries_after = verified > overlap ? verified - overlap : 0,
    .batch                 = ledgerSettings.reconcile_batch(),
  };

  ledger::Reconciler reconciler(*catalog_, *replica_, *storage_);
  const ReconcileReport report = reconciler.run(ledger::expectValid(ReconcileOptionsValidator::create(options), "the run's reconciliation options"));
  if (ledger::isClean(report))
  {
    verifiedThrough_.store(std::max(verified, report.last_journal_entry_id()));
    spdlog::info("[ledger] reconciled: {} accounts, {} postings, {} journal entries — clean",
                 report.accounts_checked(),
                 report.postings_checked(),
                 report.journal_entries_checked());
    return boxpp::ServiceResult<void>::of();
  }

  logFindings(report);
  if (report.error())
  {
    return boxpp::ServiceResult<void>::ofError(boxpp::unavailable("reconciliation stopped: " + report.error()->value()));
  }

  return boxpp::ServiceResult<void>::ofError(boxpp::internal(std::to_string(report.violations().size()) + " invariant violation(s)"));
}
