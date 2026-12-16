#include "ledger/core/AsResult.hpp"
#include "ledger/core/JsonText.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

namespace ledger::operations::balance
{

Result<JournalEntrySpec> opened(const BalanceOpened& request) noexcept
{
  return opened(
    playerAvailableAccount(request.player_id(), moneyConfigOf(request.funds())), request.funds().amount(), request.reason_id(), request.idempotency_key());
}

Result<JournalEntrySpec>
opened(const Account& openedAccount, const PositiveCents& amount, const UpdateBalanceReason reason, const std::optional<IdempotencyKey>& key) noexcept
{
  const Result<IdempotencyKey> idempotencyKey = key ? Result<IdempotencyKey>::of(*key) : asResult(IdempotencyKey::create("opening:" + openedAccount.digest()));
  if (!idempotencyKey.value)
  {
    return Result<JournalEntrySpec>::fail(idempotencyKey.error);
  }

  return journalEntrySpec({
    .operation_id      = LedgerOperation::BalanceOpened,
    .operation_version = chart::version1(),
    .reason_id         = reason,
    .idempotency_key   = *idempotencyKey.value,
    .transfers         = {transfer(houseOpeningBalanceAccount(moneyConfigOf(openedAccount), openedAccount.owner_id()), openedAccount, amount)},
  });
}

} // namespace ledger::operations::balance
