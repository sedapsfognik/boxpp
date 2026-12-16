#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/models/FundsOrZero.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

class BillingService;

namespace billing::psps::fourbill
{

// What 4bill's two webhooks share (today's processFourBillDepositWebhook / processFourBillWithdrawalWebhook
// handlers, DepositAPI.cpp:1387-1480, WithdrawalAPI.cpp:1806-1925, and the methods they call).

/// The payment's latest row, read without a lock (the checks made before asking 4bill; the write repeats
/// them on the locked row). std::nullopt for an unknown uuid.
boxpp::ServiceResult<std::optional<PaymentTransactionData>> latestRowOf(const BillingService& billing, const boxpp::Uuid& transactionUuid) noexcept;

/// The request column of a webhook's row: today's synthetic body {"transaction_uuid": "<uuid>"}.
std::string nudgeText(const boxpp::Uuid& transactionUuid) noexcept;

/// A find answer's amount_currency as a Currency, std::nullopt for a code billing doesn't know.
std::optional<billing_api::Currency> currencyOf(const std::optional<std::string>& code) noexcept;

/// `cents` in the base currency as a notification's delta; std::nullopt when negative.
std::optional<FundsOrZero> baseDelta(const BillingService& billing, std::int64_t cents) noexcept;

/// The player's BalanceUpdated notification for a webhook's row (today's notifyBalanceUpdated in the
/// handlers, after their commit; here in the row's transaction).
std::optional<boxpp::ServiceError> notifyPlayer(BillingTx& tx,
                                                const BillingService& billing,
                                                const PaymentTransactionData& row,
                                                billing_api::UpdateBalanceReason reason,
                                                const std::optional<FundsOrZero>& delta,
                                                bool bonusesUpdated) noexcept;

} // namespace billing::psps::fourbill
