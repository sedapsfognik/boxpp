#include "generated/cpp/models/WithdrawalRevisionValidator.hpp"
#include "generated/cpp/types/OwnerId.hpp"
#include "logic/core/ExpectValid.hpp"
#include "service/LedgerService.hpp"

#include <optional>

#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceErrors.hpp>

// A read, as the API's models: the engine's reads return the stored `…Data` models, and an
// AccountBalance or an Account is the stored AccountData's ancestor. A database that is down or
// busy is Unavailable (the endpoints' 503), as is a stored row the API can't show (only a corrupt
// database, or a bug, makes one: logged).

boxpp::ServiceResult<WithdrawalRevision> LedgerService::getPlayerWithdrawalRevision(const ledger_api::PlayerId& player) noexcept
{
  const std::optional<ledger_api::OwnerId> owner = ledger_api::OwnerId::create(player.value()).value;
  if (!owner)
  {
    return boxpp::ServiceResult<WithdrawalRevision>::ofError(boxpp::unavailable(logCorrupt("player " + player.toString() + " is no OwnerId")));
  }

  const auto latestJournalEntry =
    OR_503(getEngine().getLatestJournalEntry(*owner, ledger::AccountType::PlayerPendingWithdrawal, ledger::LedgerOperation::WithdrawalRequested));

  return boxpp::ServiceResult<WithdrawalRevision>::of(ledger::expectValid(WithdrawalRevisionValidator::create({
                                                                            .playerId = player,
                                                                            .revision = latestJournalEntry,
                                                                          }),
                                                                          "a withdrawal revision"));
}
