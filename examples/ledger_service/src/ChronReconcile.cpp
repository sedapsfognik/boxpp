#include "generated/cpp/service/LedgerService/endpoints/ChronReconcile.hpp"

#include "ledger/reconcile/IsClean.hpp"
#include "ledger/reconcile/Reconciler.hpp"
#include "src/glue/LedgerLifetime.hpp"
#include "src/glue/RunningLedger.hpp"

#include <cstdint>
#include <string>

#include <boxpp/service/chron/ChronResult.hpp>
#include <spdlog/spdlog.h>

// Scheduled job `chron/reconcile` (every minute, and once at startup): re-checks the ledger's
// invariants I1-I11 — postings contiguous and summing to each balance, every entry balanced, money
// conserved per currency, rake points equal to the rake, … — incrementally from each account's last
// verified checkpoint. A violation means something wrote around the engine: it is logged, never
// "fixed". A database that can't be read fails the run.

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

BOXPP_CHRON(LedgerService)
{
  const ledger_service::RunningLedger* const running = ledger_service::runningLedger();
  if (!running)
  {
    return boxpp::ChronResult::error("the ledger is not started");
  }
  ledger::Reconciler reconciler(*running->catalog, *running->storage);
  const ReconcileReport report = reconciler.run();
  if (ledger::isClean(report))
  {
    spdlog::info("[ledger] reconciled: {} accounts, {} postings, {} journal entries — clean",
                 report.accounts_checked(),
                 report.postings_checked(),
                 report.journal_entries_checked());
    return boxpp::ChronResult::ok();
  }
  logFindings(report);
  return boxpp::ChronResult::error(report.error() ? "reconciliation stopped: " + report.error()->value()
                                                  : std::to_string(report.violations().size()) + " invariant violation(s)");
}
