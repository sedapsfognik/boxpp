#include "generated/cpp/models/PlayerBalancesValidator.hpp"
#include "generated/cpp/models/storage/AccountDataValidator.hpp"
#include "generated/cpp/types/OwnerId.hpp"
#include "logic/core/ExpectValid.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// A read, as the API's models: the engine's reads return the stored `…Data` models, and an
// AccountBalance or an Account is the stored AccountData's ancestor. A database that is down or
// busy is Unavailable (the endpoints' 503), as is a stored row the API can't show (only a corrupt
// database, or a bug, makes one: logged).

boxpp::ServiceResult<PlayerBalances> LedgerService::getPlayerBalances(const ledger_api::PlayerId& player) noexcept
{
  const std::optional<ledger_api::OwnerId> owner = ledger_api::OwnerId::create(player.value()).value;
  if (!owner)
  {
    return boxpp::ServiceResult<PlayerBalances>::ofError(boxpp::unavailable(logCorrupt("player " + player.toString() + " is no OwnerId")));
  }

  const boxpp::StorageResult<std::vector<AccountData>> read = getEngine().getBalances(ledger::OwnerType::Player, *owner);
  const std::vector<AccountData>* const accounts            = boxpp::valueOf(read);
  if (!accounts)
  {
    return boxpp::ServiceResult<PlayerBalances>::ofError(boxpp::unavailable(getStorageErrorText(boxpp::errorOf(read))));
  }

  std::vector<AccountBalance> balances;
  balances.reserve(accounts->size());
  for (const AccountData& account : *accounts)
  {
    balances.push_back(AccountDataValidator::toAccountBalance(account));
  }

  return boxpp::ServiceResult<PlayerBalances>::of(ledger::expectValid(PlayerBalancesValidator::create({
                                                                        .player_id = player,
                                                                        .accounts  = balances,
                                                                      }),
                                                                      "a player's balances"));
}
