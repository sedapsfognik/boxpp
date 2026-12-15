#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/psps/InterkassaDepositNotification.hpp"
#include "generated/cpp/models/psps/InterkassaSettings.hpp"

#include <map>
#include <optional>
#include <string>

#include <boxpp/types/Uuid.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::interkassa
{

/// What Interkassa's deposit webhook records (today's POST /public/interkassa/deposit_webhook:
/// DepositAPI.cpp:1243-1314, InterkassaP2PPp.cpp:222-401), once InterkassaIntegration has decoded the form
/// (decodedBodyForm), checked its signature over every received field and validated `notification`: in one
/// transaction with the payment `uuid` locked, the payment's latest row, the duplicate guard, the `ua`
/// checkout's id, the paid amount in the base currency less the latest row's fee, and the new row: `success`
/// approves and credits it, any other state declines; the player's notification; the ledger posting after
/// the commit. `fields` are stored as the row's response. std::nullopt answers 200 empty.
std::optional<BillingFailure> recordDepositCallback(Billing& billing,
                                                    const InterkassaSettings& settings,
                                                    const InterkassaDepositNotification& notification,
                                                    const std::map<std::string, std::string>& fields,
                                                    const boxpp::Uuid& uuid) noexcept;

} // namespace billing::psps::interkassa
