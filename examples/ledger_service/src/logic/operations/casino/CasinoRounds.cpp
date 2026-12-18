#include "logic/operations/casino/CasinoRounds.hpp"

#include "logic/core/AsResult.hpp"
#include "logic/operations/Links.hpp"

#include <optional>

namespace ledger::operations::casino
{

Result<IdempotencyKey> getRoundKey(const CasinoRound& round) noexcept
{
  return asResult(IdempotencyKey::create("casino:" + round.aggregatorTxId().value()));
}

std::vector<JournalEntryLink> getRoundLinks(const CasinoRound& round) noexcept
{
  if (const std::optional<ExternalRefId>& bonusId = round.bonusId())
  {
    return {getGameRoundLink(round.roundId()), getAggregatorTxLink(round.aggregatorTxId()), getBonusLink(*bonusId)};
  }

  return {getGameRoundLink(round.roundId()), getAggregatorTxLink(round.aggregatorTxId())};
}

} // namespace ledger::operations::casino
