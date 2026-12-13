#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostFundsConfiscate.hpp"

#include "ledger/templates/chart.h"
#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /funds/confiscate on the `admin` server: FundsConfiscated. Money taken from a player for good,
// from available, pending withdrawal or a withheld withdrawal (named by its transaction). Actor and
// comment are required.

namespace
{
Receipt post(const FundsConfiscated& body) noexcept
{
  const auto unit   = ledger_service::unitOf(*body.funds());
  const auto player = body.player_id().value();
  const auto from   = [&]() -> std::optional<ledger::AccountKey>
  {
    switch (body.from())
    {
      case ledger_api::ConfiscatedFrom::Available:
        return ledger::chart::playerKey(ledger::AccountType::PlayerAvailable, player, unit);
      case ledger_api::ConfiscatedFrom::PendingWithdrawal:
        return ledger::chart::playerKey(ledger::AccountType::PlayerPendingWithdrawal, player, unit);
      case ledger_api::ConfiscatedFrom::Withheld:
        return body.transaction_id() ? std::optional<ledger::AccountKey>(
                                         ledger::chart::playerKey(ledger::AccountType::PlayerWithheld, player, unit, body.transaction_id()->value()))
                                     : std::nullopt;
      default:
        return std::nullopt;
    }
  }();
  if (!from)
  {
    return ledger_service::refused(ledger::PostingResult::Invalid, "a withheld confiscation names the withdrawal's transaction");
  }
  return ledger_service::answer(
    ledger::templates::funds::confiscated(ledger_service::meta(ledger_api::UpdateBalanceReason::FundsConfiscated, body.actor().value(), body.comment().value()),
                                          *from,
                                          ledger_service::fundsOf(*body.funds()),
                                          body.idempotency_key().value()));
}
} // namespace

BOXPP_HTTP(LedgerService, FundsConfiscated, items)
{
  return ledger_service::each<Result>(items, post);
}
