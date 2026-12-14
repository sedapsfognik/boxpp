#pragma once

#include "billing/app/Billing.hpp"
#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/ProviderAnswer.hpp"
#include "generated/cpp/models/requests/WithdrawalApprove.hpp"

namespace billing::withdrawals
{

/// The legacy approval (today's approveWithdrawalByPrm, WithdrawalAPI.cpp:1038-1216): like the V2 one but
/// the approval row has no fee, the payout is built from the original row alone (no requisites), the
/// approver's IP goes to the provider, and only InterKassa, Test and InternalCrypto are served (InternalCrypto
/// only records the approval). No BalanceUpdated notice, as today.
Outcome<ProviderAnswer> approveWithdrawalLegacy(const Billing& billing, const WithdrawalApprove& request) noexcept;

} // namespace billing::withdrawals
