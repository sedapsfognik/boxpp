#include "ledger/operations/casino/CasinoRounds.hpp"

#include "ledger/core/AsResult.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/Shards.hpp"

#include <cstdint>
#include <optional>

namespace ledger::operations::casino
{

namespace
{

// An aggregator's rounds book to this many clearing accounts (AggregatorId leaves room for 0-63).
constexpr std::uint32_t kClearingShards = 64;

} // namespace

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
  return casinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig, shardOf(round.round_id(), kClearingShards));
}

} // namespace ledger::operations::casino
