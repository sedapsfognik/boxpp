#pragma once

// Pieces of a request's JSON.

#include "MoneyConfig.hpp"
#include "ledger/core/Amount.hpp"

#include <cstdint>
#include <string>

namespace ledger::test
{

// A MoneyConfig, and Funds (any amount type: Funds, FundsOrZero, FundsChange, SignedFunds) of
// `amount` in it.
std::string moneyJson(const MoneyConfig& moneyConfig) noexcept;
std::string fundsJson(const MoneyConfig& moneyConfig, Amount amount) noexcept;

// A uuid (a payment's transaction_id, a casino deposit_id) numbered `number`: the same number, the same uuid.
std::string uuid(std::uint64_t number) noexcept;

} // namespace ledger::test
