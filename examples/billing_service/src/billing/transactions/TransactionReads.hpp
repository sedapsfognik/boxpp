#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/TransactionView.hpp"

#include <boxpp/types/Uuid.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::transactions
{

/// Today's POST /public/transaction (requestTransaction, GE:530-648; §1.8): the payment at its latest row that
/// isn't an InstantFixedDepositBonus, with the Payplace failure reason. NotFound when it has none.
/// TODO(billing): today anyone may read any payment by its uuid, with no authentication (bug B14); the public
/// server's API key is the only check here, the path names no player to compare with.
Outcome<TransactionView> transaction(Billing& billing, const boxpp::Uuid& uuid) noexcept;

} // namespace billing::transactions
