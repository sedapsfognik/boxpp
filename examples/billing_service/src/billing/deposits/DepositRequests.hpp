#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/requests/DepositRequest.hpp"
#include "generated/cpp/types/PlayerId.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::deposits
{

/// Today's POST /public/deposit (requestDeposit + requestDepositImpl, DA:174-576;
/// docs/source-notes/00-core-deposit-flow.md §1.2): checks the limits (unless a staff request says is_bot),
/// commits the DepositRequestedByPlayer row (or, refused, DepositRequestedByPlayerFailed and 400
/// DepositLimitError), dispatches to the provider's integration and tells the player's apps their balance
/// changed (BalanceUpdated, DepositLinkGenerationByPp) when an external provider started the deposit.
/// `byStaff` is the admin endpoint: only there is `is_bot` read.
Outcome<DepositStarted> requestDeposit(Billing& billing, const billing_api::PlayerId& player, const DepositRequest& request, bool byStaff) noexcept;

} // namespace billing::deposits
