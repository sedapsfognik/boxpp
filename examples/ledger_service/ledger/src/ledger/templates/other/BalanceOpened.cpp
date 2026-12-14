#include "ledger/core/AsResult.hpp"
#include "ledger/core/StableText.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::balance
{

Result<JournalEntrySpec> opened(const BalanceOpened& request) noexcept
{
  return opened(
    playerAvailableAccount(request.player_id(), moneyConfigOf(request.funds())), request.funds().amount(), request.reason_id(), request.idempotency_key());
}

Result<JournalEntrySpec>
opened(const Account& openedAccount, const PositiveCents& amount, const UpdateBalanceReason reason, const std::optional<IdempotencyKey>& key) noexcept
{
  const Result<IdempotencyKey> idempotencyKey =
    key ? Result<IdempotencyKey>::of(*key) : asResult(IdempotencyKey::create("opening:" + stableText(openedAccount)));
  if (!idempotencyKey.value)
  {
    return Result<JournalEntrySpec>::fail(idempotencyKey.error);
  }
  return journalEntrySpec({
    .template_id      = JournalTemplate::BalanceOpened,
    .template_version = chart::version1(),
    .reason_id        = reason,
    .idempotency_key  = *idempotencyKey.value,
    .transfers        = {transfer(houseOpeningBalanceAccount(moneyConfigOf(openedAccount)), openedAccount, amount)},
  });
}

} // namespace ledger::templates::balance
