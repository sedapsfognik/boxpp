#pragma once

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/types/PlayerPaymentMethodId.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::psps::fourbill
{

// The status rows 4bill's flows append (today's TransactionParams + UpdateBalanceParams of each
// updateBalance call in FourBillPixPp.cpp / FourBillMercadoPagoPp.cpp).

/// The row of `type` after `previous` (same uuid, player and provider), in the money config, amount and fee
/// given, with the payment method, 4bill's id, what billing sent and what came back when given; no country
/// tax (4bill's rows never carry one). Internal when the amount or the fee is out of range (a negative fee).
boxpp::ServiceResult<NewPaymentTransactionData> getNextRow(const PaymentTransactionData& previous,
                                                           billing_api::TransactionType type,
                                                           billing_api::MoneyType moneyType,
                                                           billing_api::Currency currency,
                                                           std::int64_t amountCents,
                                                           std::int64_t feeCents,
                                                           const std::optional<billing_api::PlayerPaymentMethodId>& getPaymentMethod,
                                                           const std::optional<std::string>& pspTransactionId,
                                                           const std::optional<std::string>& sent,
                                                           const std::optional<std::string>& received) noexcept;

} // namespace billing::psps::fourbill
