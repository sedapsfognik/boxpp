#include "logic/operations/casino/RollbackLegs.hpp"

#include "RolledBackValidator.hpp"
#include "TransferData.hpp"
#include "logic/core/ExpectValid.hpp"

#include <boxpp/types/ValueResult.hpp>

namespace ledger::operations::casino
{

std::vector<RolledBack> getLegs(const JournalEntryData& entry, const std::function<std::optional<Account>(const AccountId&)>& accountOf) noexcept
{
  std::vector<RolledBack> legs;
  if (!accountOf)
  {
    return legs; // nothing names the accounts
  }

  for (const TransferData& storedTransfer : entry.transfers())
  {
    const std::optional<Account> fromAccount = accountOf(storedTransfer.fromAccountId());
    const std::optional<Account> toAccount   = accountOf(storedTransfer.toAccountId());
    if (!fromAccount || !toAccount)
    {
      continue;
    }

    const bool fromAggregator = fromAccount->typeId() == AccountType::CasinoAggregatorClearing;
    const bool toAggregator   = toAccount->typeId() == AccountType::CasinoAggregatorClearing;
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
                                 .typeId   = fromAggregator ? toAccount->typeId() : fromAccount->typeId(),
                                 .toPlayer = *toPlayer.value,
                               }),
                               "a casino rollback leg"));
  }

  return legs;
}

} // namespace ledger::operations::casino
