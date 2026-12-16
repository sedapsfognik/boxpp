#include "ledger/operations/casino/RollbackLegs.hpp"

#include "RolledBackValidator.hpp"
#include "TransferData.hpp"
#include "ledger/core/ExpectValid.hpp"

#include <boxpp/types/ValueResult.hpp>

namespace ledger::operations::casino
{

std::vector<RolledBack> legsOf(const JournalEntryData& entry, const std::function<std::optional<Account>(const AccountId&)>& accountOf) noexcept
{
  std::vector<RolledBack> legs;
  if (!accountOf)
  {
    return legs; // nothing names the accounts
  }

  for (const TransferData& storedTransfer : entry.transfers())
  {
    const std::optional<Account> fromAccount = accountOf(storedTransfer.from_account_id());
    const std::optional<Account> toAccount   = accountOf(storedTransfer.to_account_id());
    if (!fromAccount || !toAccount)
    {
      continue;
    }

    const bool fromAggregator = fromAccount->type_id() == AccountType::CasinoAggregatorClearing;
    const bool toAggregator   = toAccount->type_id() == AccountType::CasinoAggregatorClearing;
    if (fromAggregator == toAggregator)
    {
      continue;
    }

    // A win moved money to the player-side account (> 0), a stake from it (< 0). A transfer's amount
    // is at least 1, so neither is 0.
    const boxpp::ValueResult<NonZeroCents> toPlayer = NonZeroCents::create(fromAggregator ? +storedTransfer.amount() : -storedTransfer.amount());
    if (!toPlayer.value)
    {
      continue;
    }

    legs.push_back(expectValid(RolledBackValidator::create({
                                 .type_id   = fromAggregator ? toAccount->type_id() : fromAccount->type_id(),
                                 .to_player = *toPlayer.value,
                               }),
                               "a casino rollback leg"));
  }

  return legs;
}

} // namespace ledger::operations::casino
