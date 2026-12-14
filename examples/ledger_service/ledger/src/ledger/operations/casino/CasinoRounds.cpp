#include "ledger/operations/casino/CasinoRounds.hpp"

#include "ledger/core/AsResult.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/Shards.hpp"
#include "ledger/operations/chart/ShardCount.hpp"

#include <cstdint>
#include <optional>

namespace ledger::operations::casino
{

Result<IdempotencyKey> roundKey(const CasinoRound& round) noexcept
{
  return asResult(IdempotencyKey::create("casino:" + round.aggregator_tx_id().value()));
}

std::vector<JournalEntryLink> roundLinks(const CasinoRound& round) noexcept
{
  if (const std::optional<ExternalRefId>& bonusId = round.bonus_id())
  {
    return {gameRoundLink(round.round_id()), aggregatorTxLink(round.aggregator_tx_id()), bonusLink(*bonusId)};
  }
  return {gameRoundLink(round.round_id()), aggregatorTxLink(round.aggregator_tx_id())};
}

Account roundClearingAccount(const CasinoRound& round, const MoneyConfig& moneyConfig) noexcept
{
  return casinoAggregatorClearingAccount(
    round.aggregator_id(), moneyConfig, shardOf(round.round_id(), chart::shardCount(AccountType::CasinoAggregatorClearing)));
}

} // namespace ledger::operations::casino
