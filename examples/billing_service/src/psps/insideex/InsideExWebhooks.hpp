#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/models/psps/InsideExCallbackData.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

class BillingService;

namespace billing::psps::insideex
{

// What InsideEx's callbacks read and record (today's InsideExPp::process{Deposit,Withdrawal}Webhook), for
// InsideExIntegration, which checks the signature over `data` before anything else is read. The body is
// today's envelope {"data": "<JSON text>"}, the text holding {"data": {…}, "signature": "…"}. Each records
// one row in one transaction, the payment locked, and delivers its ledger posting after the commit.
// std::nullopt: answered 200.

/// The callback inside today's envelope {"data": "<JSON text>"} (DepositAPI.cpp:1561-1567,
/// WithdrawalAPI.cpp:1933-1940).
boxpp::ServiceResult<nlohmann::json> getCallback(const std::string& body) noexcept;

/// The fields today's code reads from the callback's `data` (which must be there).
boxpp::ServiceResult<InsideExCallbackData> getData(const nlohmann::json& callback) noexcept;

/// The deposit `uuid`'s next row for the callback's `data`; `callback` is stored as the row's response.
std::optional<boxpp::ServiceError>
recordDepositCallback(BillingService& billing, const boxpp::Uuid& uuid, const InsideExCallbackData& data, const nlohmann::json& callback) noexcept;

/// The withdrawal `uuid`'s next row for the callback's `data`; `callback` is stored as the row's response.
std::optional<boxpp::ServiceError>
recordPayoutCallback(BillingService& billing, const boxpp::Uuid& uuid, const InsideExCallbackData& data, const nlohmann::json& callback) noexcept;

} // namespace billing::psps::insideex
