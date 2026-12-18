#pragma once

#include "generated/cpp/models/MoneyConfig.hpp"
#include "generated/cpp/models/WithdrawalMethod.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

// The legacy "mandatory methods" model (today's getMandatoryWithdrawalMethods and the V1 request and
// hints around it, WithdrawalAPI.cpp:402-517, 2601-2658, 2779-2800): money goes back the way it came,
// deposit by deposit, before the player may choose. A method's `account` holds the payment method's
// `data` (JSON text) until withParsedAccounts / compressByAccount read the account out of it.

/// The deposits a withdrawal must go back to, oldest first: every DepositWebhookApprovedByPaymentProvider
/// row of the money config with a payment method in `dataByMethod` (method id → its data), less the
/// paid-out withdrawals (WithdrawalWebhookApprovedByPaymentProvider) taken from the front while the front
/// deposit has the payout's method. `rows` oldest first. An Internal failure for a row whose amount
/// isn't a FundsOrZero (a bug).
boxpp::ServiceResult<std::vector<WithdrawalMethod>> getMandatoryMethods(const std::vector<PaymentTransactionData>& rows,
                                                                        const std::map<std::int64_t, std::string>& dataByMethod,
                                                                        const MoneyConfig& moneyConfig) noexcept;

/// `amount` less the methods' funds (negative when they cover more).
std::int64_t getRemainingAmount(const std::vector<WithdrawalMethod>& methods, std::int64_t amount) noexcept;

/// The methods that cover `amount`, first first: the last kept one cut to what is left, the rest dropped.
std::vector<WithdrawalMethod> coverAmount(const std::vector<WithdrawalMethod>& methods, std::int64_t amount) noexcept;

/// A method with other funds, std::nullopt when the amount isn't a FundsOrZero.
std::optional<WithdrawalMethod> withFunds(const WithdrawalMethod& method, std::int64_t amount) noexcept;

/// The `account` of a payment method's data (`{"account": "…"}`), std::nullopt when the data isn't JSON
/// with a string `account`.
std::optional<std::string> getAccountOfData(const std::string& data) noexcept;

/// Every method with its data replaced by the account in it. An Internal failure for data without one
/// (today a 500).
boxpp::ServiceResult<std::vector<WithdrawalMethod>> withParsedAccounts(const std::vector<WithdrawalMethod>& methods) noexcept;

/// Neighbouring methods with the same account merged (funds summed, the first one's method and provider
/// kept), each with its account. An Internal failure as withParsedAccounts.
boxpp::ServiceResult<std::vector<WithdrawalMethod>> compressByAccount(const std::vector<WithdrawalMethod>& methods) noexcept;

} // namespace billing::withdrawals
