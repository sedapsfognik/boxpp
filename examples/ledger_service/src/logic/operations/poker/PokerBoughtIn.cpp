#include "logic/core/AsCents.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/poker/DrainAndClose.hpp"
#include "logic/operations/poker/PokerOperations.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace ledger::operations::poker
{

Result<JournalEntrySpec> boughtIn(const PlayerId& playerId,
                                  const MoneyConfig& moneyConfig,
                                  const ExternalRefId& waitlistEntryId,
                                  const ExternalRefId& tableId,
                                  const IdempotencyKey& getIdempotencyKey) noexcept
{
  const Account playerInWaitlistAccount = getPlayerInWaitlistAccount(playerId, moneyConfig, waitlistEntryId);
  const Account playerInPlayAccount     = getPlayerInPlayAccount(playerId, moneyConfig, tableId);
  return drainAndClose(LedgerOperation::PokerBoughtIn,
                       UpdateBalanceReason::BuyIn,
                       idempotencyKey,
                       {getGameSessionLink(tableId)},
                       playerInWaitlistAccount,
                       playerInPlayAccount,
                       "waitlist entry");
}

} // namespace ledger::operations::poker
