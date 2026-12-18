#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/models/psps/UnityFinanceDepositNotification.hpp"
#include "generated/cpp/models/psps/UnityFinanceSettings.hpp"

#include <map>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

class BillingService;

namespace billing::psps::unityfinance
{

// What UnityFinance's deposit webhook reads and records (today's POST /public/unityfinance/deposit_webhook:
// DepositAPI.cpp:1482-1553, UnityFinancePp.cpp:209-444), once UnityFinanceIntegration has decoded the form as
// today (getDecodedBodyForm) and checked its signature over every received `ik_` field.

/// The decoded form's fields as the notification: a BadRequest when a required field is missing.
boxpp::ServiceResult<UnityFinanceDepositNotification> getNotification(const std::map<std::string, std::string>& fields) noexcept;

/// In one transaction with the payment `uuid` locked: its latest row, the duplicate guard, the checkout id, the
/// status, the paid amount in the base currency, the new row (approved: a credit of the amount requested at
/// link generation; `fields` as the row's response) and the player's notification; the ledger posting after
/// the commit. std::nullopt answers 200 empty; a failed conversion is answered after its row is committed.
std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing,
                                                         const UnityFinanceSettings& settings,
                                                         const UnityFinanceDepositNotification& notification,
                                                         const std::map<std::string, std::string>& fields,
                                                         const boxpp::Uuid& uuid) noexcept;

} // namespace billing::psps::unityfinance
