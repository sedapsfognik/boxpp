#pragma once

#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

/// A manager's or the player's row on a withdrawal (approve, decline, cancel), as today's
/// saveTransaction writes it: `from`'s uuid, player, money, amount, provider and payment method, the
/// given fee and country tax (today's TransactionParams: 0 when unset), the response text (a comment or
/// a review envelope) when there is one.
boxpp::ServiceResult<NewPaymentTransactionData> getDecisionRow(const PaymentTransactionData& from,
                                                               billing_api::TransactionType type,
                                                               std::int64_t fee,
                                                               std::int64_t countryTax,
                                                               const std::optional<std::string>& response) noexcept;

} // namespace billing::withdrawals
