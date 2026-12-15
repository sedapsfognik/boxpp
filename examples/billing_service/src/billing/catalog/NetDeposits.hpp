#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/NetDeposit.hpp"
#include "generated/cpp/models/requests/NetDepositQuery.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <vector>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::catalog
{

/// The sum of a player's approved deposits and paid withdrawals in a money config, and the first and last of
/// their times (absent without any). TODO(billing): withdrawals are added, not subtracted: the value is the volume,
/// not the net (bug B24, GE:1300-1310); kept.
NetDeposit netDepositOf(const std::vector<PaymentTransactionData>& rows, const NetDepositQuery& query) noexcept;

/// Today's GET /public/deposit/net (requestNetDeposit, GE:1282-1326).
Outcome<NetDeposit> netDeposit(Billing& billing, const NetDepositQuery& query) noexcept;

} // namespace billing::catalog
