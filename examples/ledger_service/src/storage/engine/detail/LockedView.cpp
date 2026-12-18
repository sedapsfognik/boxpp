#include "storage/engine/detail/LockedView.hpp"

#include "logic/core/AsCents.hpp"

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

LockedView::LockedView(const std::map<Account, AccountData>& states) noexcept : states_(states)
{
}

Cents LockedView::getBalance(const Account& account) const noexcept
{
  const AccountData* const state = getState(account);
  return state ? state->balance() : asCents(0);
}

AccountStatus LockedView::getStatus(const Account& account) const noexcept
{
  const AccountData* const state = getState(account);
  return state ? state->status_id() : AccountStatus::Closed;
}

const std::optional<std::string>& LockedView::getMisuse() const noexcept
{
  return misuse_;
}

const AccountData* LockedView::getState(const Account& account) const noexcept
{
  const AccountData* const found = boxpp::valueAt(states_, account);
  if (!found && !misuse_)
  {
    misuse_ = "planner read an undeclared account: " + account.toJson();
  }

  return found;
}

} // namespace ledger
