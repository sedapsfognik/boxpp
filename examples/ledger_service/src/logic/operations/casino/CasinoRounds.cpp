#include "logic/operations/casino/CasinoRounds.hpp"

#include "logic/core/AsResult.hpp"
#include "logic/operations/Links.hpp"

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

} // namespace ledger::operations::casino
