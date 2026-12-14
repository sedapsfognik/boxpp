#include "ledger/core/AsResult.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::tournament
{

Result<JournalEntrySpec> closed(const TournamentClosed& request) noexcept
{
  const auto key = asResult(IdempotencyKey::create("tournament:" + request.tournament_id().value() + ":close"));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }
  const Account poolAccount       = tournamentPoolAccount(request.tournament_id(), request.money_config());
  const Account feeIncomeAccount  = houseFeeIncomeAccount(request.money_config());
  const Account chipIssuerAccount = tournamentChipIssuerAccount(request.tournament_id(), request.chip_config());
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::TournamentClosed,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::TournamentClosed,
      .idempotency_key  = *key.value,
      .links            = {competitionLink(request.tournament_id())},
      .reads            = {poolAccount, feeIncomeAccount, chipIssuerAccount},
      .planner_input    = "close",
      .close_after      = {poolAccount, chipIssuerAccount},
    },
    // Already closed: nothing to do.
    [poolAccount, feeIncomeAccount](const BalanceView& view) noexcept
    {
      return view.status(poolAccount) == AccountStatus::Open ? moves({transferIfAny(poolAccount, feeIncomeAccount, view.balance(poolAccount))}) : planned({});
    });
}

} // namespace ledger::templates::tournament
