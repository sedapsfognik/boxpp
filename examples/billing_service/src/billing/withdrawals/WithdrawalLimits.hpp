#pragma once

#include "billing/players/PlayerDirectory.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/MoneyConfig.hpp"
#include "generated/cpp/models/account/BillingPlayerProfile.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/withdrawals/GlobalWindowUsage.hpp"
#include "generated/cpp/models/withdrawals/WithdrawalLimitVerdict.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

// Today's BalanceController::checkLimits for a withdrawal request (BalanceController.cpp:2782-2866): the
// data it reads, then LimitRules. A caller refuses the withdrawal when the verdict's `corrected` is less
// than it asked; a partial withdrawal is never made.

/// The verdict on withdrawing `delta` of `moneyConfig` to `provider` for the player of `profile`, whose
/// available balance is `available` (the ledger's): Ludoman (account_service), the Mastercard BIN of a
/// PayplaceCard card, the requisite match of the Payplace payouts, the provider's bounds, the mandatory
/// remainder of bonus players, the low balance and the global limits, in today's order. `externalId` is
/// the card or IBAN the payout goes to ("" when the caller has none: the legacy request and the hints).
boxpp::ServiceResult<WithdrawalLimitVerdict> checkWithdrawalLimits(const PlayerDirectory& players,
                                                                   const BillingSettings& settings,
                                                                   BillingTx& tx,
                                                                   const BillingPlayerProfile& profile,
                                                                   std::int64_t available,
                                                                   const MoneyConfig& moneyConfig,
                                                                   std::int64_t delta,
                                                                   billing_api::PspId psp,
                                                                   const std::string& externalId) noexcept;

/// Each configured global withdrawal limit (daily 1 day, weekly 7, monthly 31, in that order) with what
/// the player was paid out in its window: WithdrawalWebhookApprovedByPaymentProvider rows of the money
/// config since now − the window.
boxpp::ServiceResult<std::vector<GlobalWindowUsage>>
globalWithdrawalUsage(const BillingSettings& settings, BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) noexcept;

} // namespace billing::withdrawals
