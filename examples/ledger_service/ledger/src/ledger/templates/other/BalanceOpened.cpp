#include "OtherShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::balance
{

R opened(const BalanceOpened& request) noexcept
{
  return opened(
    playerAvailableAccount(request.player_id(), moneyConfigOf(request.funds())), request.funds().amount(), request.reason_id(), request.idempotency_key());
}

R opened(const Account& openedAccount, const PositiveCents& amount, const UpdateBalanceReason reason, const std::optional<IdempotencyKey>& key) noexcept
{
  const auto idempotencyKey = key ? Result<IdempotencyKey>::of(*key) : made(IdempotencyKey::create("opening:" + toText(openedAccount)));
  if (!idempotencyKey.value)
  {
    return R::fail(idempotencyKey.error);
  }
  return spec({
    .template_id      = JournalTemplate::BalanceOpened,
    .template_version = chart::version1(),
    .reason_id        = reason,
    .idempotency_key  = *idempotencyKey.value,
    .transfers        = {transfer(houseOpeningBalanceAccount(moneyConfigOf(openedAccount)), openedAccount, amount)},
  });
}

} // namespace ledger::templates::balance
