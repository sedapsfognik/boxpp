#include "generated/cpp/service/LedgerService/endpoints/ChronReconcile.hpp"
#include "src/Ledger.hpp"

#include "ledger/reconcile/reconciler.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <exception>
#include <string>

// Scheduled job `chron/reconcile` (every minute, and once at startup): re-checks the ledger's
// invariants I1-I10 — postings contiguous and summing to each balance, every entry balanced, money
// conserved per currency, … — incrementally from each account's last verified checkpoint. A
// violation means something wrote around the engine: it is logged, never "fixed".

// clang-format off
BOXPP_CHRON(LedgerService)
// clang-format on
{
  try
  {
    ledger::Reconciler reconciler(ledger_service::catalog(), ledger_service::storage());
    const auto report = reconciler.run();
    if (report.clean())
    {
      spdlog::info("[ledger] reconciled: {} accounts, {} postings, {} entries — clean", report.accountsChecked, report.postingsChecked,
                   report.entriesChecked);
      return boxpp::ChronResult::ok();
    }
    const std::size_t shown = std::min<std::size_t>(report.violations.size(), 20);
    for (std::size_t i = 0; i < shown; ++i)
    {
      const auto& v = report.violations[i];
      spdlog::error("[ledger] {} violated on #{}: {}", v.invariant, v.subject, v.message);
    }
    return boxpp::ChronResult::error(std::to_string(report.violations.size()) + " invariant violation(s)");
  }
  catch (const std::exception& e)
  {
    return boxpp::ChronResult::error(std::string("reconciliation failed: ") + e.what());
  }
}
