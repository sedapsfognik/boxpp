#pragma once

#include "Account.hpp"
#include "ledger/core/Planner.hpp"

namespace ledger::templates::other
{

// Burns every chip `heldAccount` holds back to the issuer under the lock and closes it; nothing when
// it holds none.
Planner burnAll(const Account& heldAccount, const Account& chipIssuerAccount) noexcept;

} // namespace ledger::templates::other
