#include "billing/ledger/LedgerPort.hpp"

#include "generated/cpp/clients/LedgerServicePublicClient.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <boxpp/Fatal.hpp>

namespace billing::ledger
{

LedgerPort::LedgerPort(const billing_api::LedgerServicePublicClient& reads) noexcept : reads_(reads)
{
}

boxpp::ServiceResult<billing_api::Cents> LedgerPort::getAvailableBalance(const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) const noexcept
{
  const boxpp::ClientResult<PlayerBalances> playerBalances = reads_.getPlayerBalances({.player_id = player});
  if (!playerBalances.ok() || !playerBalances.data)
  {
    return boxpp::ServiceResult<billing_api::Cents>::ofError(unavailable("the ledger's balances: " + playerBalances.error.value_or("no answer")));
  }

  for (const AccountBalance& account : playerBalances.data->accounts())
  {
    if (account.type_id() == billing_api::AccountType::PlayerAvailable && account.money_type_id() == moneyConfig.money_type_id() &&
        account.currency_id() == moneyConfig.currency_id())
    {
      return boxpp::ServiceResult<billing_api::Cents>::of(account.balance());
    }
  }

  // No such account yet: nothing available.
  const std::optional<billing_api::Cents> zero = billing_api::Cents::create(0).value;
  if (!zero)
  {
    boxpp::fatal("0 is not Cents");
  }

  return boxpp::ServiceResult<billing_api::Cents>::of(*zero);
}

} // namespace billing::ledger
