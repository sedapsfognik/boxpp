#pragma once

#include "Account.hpp"
#include "AccountData.hpp"
#include "logic/core/BalanceView.hpp"

#include <map>
#include <optional>
#include <string>

namespace ledger
{

// What a planner sees while the engine holds the locks: the locked accounts' balances and statuses.
// An account the journal entry didn't declare reads 0 / Closed, and the first one is remembered
// (misuse()), so the engine refuses the journal entry.
class LockedView final : public BalanceView
{
public:
  explicit LockedView(const std::map<Account, AccountData>& states) noexcept;

  Cents getBalance(const Account& account) const noexcept override;
  AccountStatus getStatus(const Account& account) const noexcept override;

  // The first account the planner read without declaring it.
  const std::optional<std::string>& getMisuse() const noexcept;

private:
  const AccountData* getState(const Account& account) const noexcept;

  const std::map<Account, AccountData>& states_;
  mutable std::optional<std::string> misuse_;
};

} // namespace ledger
