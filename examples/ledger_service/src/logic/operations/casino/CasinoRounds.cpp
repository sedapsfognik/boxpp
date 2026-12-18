#include "logic/operations/casino/CasinoRounds.hpp"

#include "logic/core/AsResult.hpp"
#include "logic/operations/Links.hpp"

#include <optional>

namespace ledger::operations::casino
{

Result<IdempotencyKey> getRoundKey(const CasinoRound& round) noexcept
{
  return asResult(IdempotencyKey::create("casino:" + round.aggregator_tx_id().value()));
}

std::vector<JournalEntryLink> getRoundLinks(const CasinoRound& round) noexcept
{
  if (const std::optional<ExternalRefId>& bonusId = round.bonus_id())
  {
    return {getGameRoundLink(round.round_id()), getAggregatorTxLink(round.aggregator_tx_id()), getBonusLink(*bonusId)};
  }

  return {getGameRoundLink(round.round_id()), getAggregatorTxLink(round.aggregator_tx_id())};
}

} // namespace ledger::operations::casino
