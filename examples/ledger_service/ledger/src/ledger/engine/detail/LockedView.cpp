#include "ledger/engine/detail/LockedView.hpp"

#include "ledger/core/AsCents.hpp"
#include "ledger/core/StableText.hpp"

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

LockedView::LockedView(const std::map<Account, AccountData>& states) noexcept : states_(states)
{
}

Cents LockedView::balance(const Account& account) const noexcept
{
  const AccountData* const state = stateOf(account);
  return state ? state->balance() : asCents(0);
}

AccountStatus LockedView::status(const Account& account) const noexcept
{
  const AccountData* const state = stateOf(account);
  return state ? state->status_id() : AccountStatus::Closed;
}

const std::optional<std::string>& LockedView::misuse() const noexcept
{
  return misuse_;
}

const AccountData* LockedView::stateOf(const Account& account) const noexcept
{
  const AccountData* const found = boxpp::valueAt(states_, account);
  if (!found && !misuse_)
  {
    misuse_ = "planner read an undeclared account: " + stableText(account);
  }
  return found;
}

} // namespace ledger
