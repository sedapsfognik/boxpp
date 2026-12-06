#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerWithdrawalRevision.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/chart.h"

using boxpp::HttpResult;

// GET /players/{player}/withdrawal_revision on the `public` server: the entry of the player's
// latest withdrawal request, 0 if none (HANDOVER, D-R4).

// clang-format off
BOXPP_HTTP(LedgerService, PlayerRef, query)
// clang-format on
{
  const auto player   = query->player().value();
  const auto revision = ledger_service::engine().latestEntryOf(player, ledger::chart::acct::PlayerPendingWithdrawal, ledger::chart::tpl::WithdrawalRequest);
  return HttpResult<WithdrawalRevision>(WithdrawalRevisionValidator::create(player, revision.value_or(0)));
}
