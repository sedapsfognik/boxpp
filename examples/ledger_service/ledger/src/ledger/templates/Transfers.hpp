#pragma once

// The transfers a template or a planner builds. A request's amount is already positive, so its
// transfer can't fail and the builder returns the TransferLine; a computed Amount can be 0 or less,
// so its transfer is a Result.

#include "Account.hpp"
#include "Plan.hpp"
#include "TransferLine.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/Result.hpp"

#include <optional>
#include <vector>

#include <initializer_list>

namespace ledger::templates
{

// `amount` from → to: a request's amount, already positive, so always a transfer.
TransferLine
transfer(const Account& fromAccount, const Account& toAccount, const PositiveCents& amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;
// A computed `amount` from → to: refused when it is 0 or less (a transfer moves money one way, never
// nothing).
Result<TransferLine>
transfer(const Account& fromAccount, const Account& toAccount, Amount amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;
// 1, the amount of a counter that is a flag (a live bonus, a player's live-bonus slot).
PositiveCents one() noexcept;

// A planner's transfer: none for 0 (the balances often leave nothing to move), refused for a
// negative amount.
Result<std::optional<TransferLine>>
transferIfAny(const Account& fromAccount, const Account& toAccount, Amount amount, const std::optional<GroupRef>& group = std::nullopt) noexcept;
// A planner's Plan: the transfers there are, and the accounts to close. The first refused transfer
// rejects the journal entry (PreconditionFailed) with its error.
Plan moves(std::initializer_list<Result<std::optional<TransferLine>>> transfers, std::vector<Account> closeAfter = {}) noexcept;

} // namespace ledger::templates
