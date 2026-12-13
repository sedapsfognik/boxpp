#pragma once

// What several templates of this module (tournaments, promotions, operations) share. Private to
// src/templates/other/: the module's API is ledger/templates/other.h.

#include "FundsChange.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"
#include "ledger/templates/Common.hpp"

#include <optional>
#include <string>
#include <vector>

#include <initializer_list>

namespace ledger::templates
{

using R = Result<JournalEntrySpec>;

namespace other
{

using ledger_api::CentsOrZero;

// A request's amount that may be 0 (a freeroll's buy-in, a fee waived, chips issued later) from →
// to: none for 0. Never refused: the amount is never negative.
std::optional<TransferLine> transferIfAny(const Account& fromAccount, const Account& toAccount, const CentsOrZero& amount) noexcept;

// The transfers that move something, in their order.
std::vector<TransferLine> moving(std::initializer_list<std::optional<TransferLine>> transfers) noexcept;

// Burns every chip `heldAccount` holds back to the issuer under the lock and closes it; nothing when
// it holds none.
Planner burnAll(const Account& heldAccount, const Account& chipIssuerAccount) noexcept;

// A signed change between a house account and the player's available money: a positive amount
// from the house, a negative one back to it. Refused for 0 and for the lowest int64.
Result<TransferLine> signedTransfer(const Account& houseAccount, const Account& availableAccount, const FundsChange& funds) noexcept;

// The refusal of a request whose amounts are in different money configs.
std::string notOneMoneyConfig() noexcept;

} // namespace other

} // namespace ledger::templates
