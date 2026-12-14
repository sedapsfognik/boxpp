#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::p2p
{

Result<JournalEntrySpec> transferred(const P2pTransferred& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const Account senderAccount   = playerAvailableAccount(request.from_player_id(), moneyConfig);
  const Account receiverAccount = playerAvailableAccount(request.to_player_id(), moneyConfig);
  return journalEntrySpec({
    .template_id      = JournalTemplate::P2pTransferred,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::TransferMoneyP2P,
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {transfer(senderAccount, receiverAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::p2p
