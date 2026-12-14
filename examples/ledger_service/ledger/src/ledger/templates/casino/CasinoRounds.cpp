#include "ledger/templates/casino/CasinoRounds.hpp"

#include "ledger/core/AsResult.hpp"
#include "ledger/templates/Links.hpp"

#include <optional>

namespace ledger::templates::casino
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

} // namespace ledger::templates::casino
