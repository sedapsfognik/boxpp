#pragma once

#include "Account.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/ProtocolTypes.hpp"

namespace ledger
{

// Read access to the locked accounts while a planner runs. An account the draft didn't declare
// (transfers, reads or close_after) isn't locked: it reads 0 / Closed and the engine refuses the
// journal entry as Invalid.
class BalanceView
{
public:
  virtual ~BalanceView() noexcept                                     = default;
  virtual Amount balance(const Account& account) const noexcept       = 0;
  virtual AccountStatus status(const Account& account) const noexcept = 0;
};

} // namespace ledger
