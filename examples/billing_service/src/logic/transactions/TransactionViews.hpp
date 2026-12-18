#pragma once

#include "generated/cpp/models/TransactionView.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace billing::transactions
{

// A payment row as the player sees it (today's POST /public/transaction answer, GE:567-607, and each item of
// POST /public/transactions, GE:470-487).

/// A Payplace row's failure reason id, read back from the provider's answer it stores: present when that answer
/// is a JSON object with data.attributes (GE:589-607), the reason's number (Invalid, 0, when it has none).
/// std::nullopt for other providers and other answers.
std::optional<std::uint32_t> getPayplaceFailureReasonId(const PaymentTransactionData& row) noexcept;

/// The row's view: its uuid, provider (number and name), money config, amount, fee, type, resolution, time and
/// the Risk Manager's comment its response carries; the Payplace failure reason when `withFailureReason` (the
/// single read has it, the list doesn't). TODO(account_service): bonuses (today the deposit bonus and the
/// InstantFixedDepositBonus row of an approved deposit, GE:609-632) are account_service's; the list is empty.
TransactionView getTransactionView(const PaymentTransactionData& row, bool withFailureReason) noexcept;

} // namespace billing::transactions
