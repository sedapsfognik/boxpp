#include "logic/core/AsResult.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"

namespace ledger::operations::balance
{

Result<JournalEntrySpec>
opened(const Account& openedAccount, const PositiveCents& amount, const UpdateBalanceReason reason, const std::optional<IdempotencyKey>& key) noexcept
{
  const Result<IdempotencyKey> idempotencyKey = key ? Result<IdempotencyKey>::of(*key) : asResult(IdempotencyKey::create("opening:" + openedAccount.digest()));
  if (!idempotencyKey.value)
  {
    return Result<JournalEntrySpec>::fail(idempotencyKey.error);
  }

  return getJournalEntrySpec({
    .operation_id      = LedgerOperation::BalanceOpened,
    .operation_version = chart::version1(),
    .reason_id         = reason,
    .idempotency_key   = *idempotencyKey.value,
    .transfers         = {transfer(getHouseOpeningBalanceAccount(getMoneyConfig(openedAccount), openedAccount.owner_id()), openedAccount, amount)},
  });
}

} // namespace ledger::operations::balance
