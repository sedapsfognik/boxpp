#include "generated/cpp/models/PlayerBalancesValidator.hpp"
#include "generated/cpp/models/storage/AccountDataValidator.hpp"
#include "generated/cpp/types/OwnerId.hpp"
#include "logic/core/ExpectValid.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceErrors.hpp>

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

  const auto balances = OR_503(getEngine().getBalances(ledger::OwnerType::Player, *owner));

  std::vector<AccountBalance> accountBalances;
  accountBalances.reserve(balances.size());
  for (const AccountData& account : balances)
  {
    accountBalances.push_back(AccountDataValidator::toAccountBalance(account));
  }

  return boxpp::ServiceResult<PlayerBalances>::of(ledger::expectValid(PlayerBalancesValidator::create({
                                                                        .playerId = player,
                                                                        .accounts = accountBalances,
                                                                      }),
                                                                      "a player's balances"));
}
