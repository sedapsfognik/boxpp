#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/MoneyConfig.hpp"
#include "generated/cpp/models/WithdrawalMethod.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <cstdint>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

// The legacy model's methods, read from billing's database (their `account` is the payment method's
// data; MandatoryMethods reads the account out of it).

/// The deposits a withdrawal of the money config must go back to (MandatoryMethods::mandatoryMethods
/// over the player's approved deposits and paid-out withdrawals joined to their payment methods).
/// TODO(billing): today's query has no ORDER BY although the FIFO depends on it (bug B17); here the rows
/// go oldest first. Today: WithdrawalAPI.cpp:2614-2620.
boxpp::ServiceResult<std::vector<WithdrawalMethod>>
loadMandatoryMethods(BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) noexcept;

/// Every approved deposit of the player joined to its payment method, each offered for `remaining` of
/// the money config (the hints' optional methods; duplicates and other money configs included, as
/// today: bug B18).
boxpp::ServiceResult<std::vector<WithdrawalMethod>>
loadDepositMethods(BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig, std::int64_t remaining) noexcept;

} // namespace billing::withdrawals
