#pragma once

#include "generated/cpp/enums/TransactionType.hpp"

namespace billing::withdrawals
{

/// Whether a payment row's type is a withdrawal's (today's TransactionTypeTools::getWithdrawalTransactionTypes,
/// engine/src/TransactionType.cpp:51-75).
bool isWithdrawalType(billing_api::TransactionType type) noexcept;

} // namespace billing::withdrawals
