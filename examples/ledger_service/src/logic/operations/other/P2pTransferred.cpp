#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"

namespace ledger::operations::p2p
{

Result<JournalEntrySpec> transferred(const P2pTransferred& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const Account senderAccount   = playerAvailableAccount(request.from_player_id(), moneyConfig);
  const Account receiverAccount = playerAvailableAccount(request.to_player_id(), moneyConfig);
  return journalEntrySpec({
    .operation_id      = LedgerOperation::P2pTransferred,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::TransferMoneyP2P,
    .idempotency_key   = request.idempotency_key(),
    .transfers         = {transfer(senderAccount, receiverAccount, request.funds().amount())},
  });
}

} // namespace ledger::operations::p2p
