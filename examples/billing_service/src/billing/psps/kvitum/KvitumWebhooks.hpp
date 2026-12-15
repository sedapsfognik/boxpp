#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/psps/KvitumDepositCallback.hpp"

#include <map>
#include <optional>
#include <string>

#include <boxpp/types/Uuid.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::kvitum
{

/// What Kvitum's deposit callback records (today's KvitumPp::processDepositWebhook), for an approval and a
/// rejection alike (callback_url = callback_rejected_url), once KvitumIntegration has read the form
/// (`fields`, validated as `callback`) and checked its signature: in one transaction with the payment `uuid`
/// (the callback's shop_order_id) locked, the duplicate check, the paid funds (client_price in ps_currency)
/// converted to the base currency less the fee stored at link time, then
/// DepositWebhookApprovedByPaymentProvider (credits the player through the ledger) or
/// DepositWebhookDeclinedByPaymentProvider, and the player's BalanceUpdated event. The ledger posting is
/// delivered after the commit. std::nullopt: answered 200.
std::optional<BillingFailure> recordDepositCallback(Billing& billing,
                                                    const KvitumDepositCallback& callback,
                                                    const std::map<std::string, std::string>& fields,
                                                    const boxpp::Uuid& uuid) noexcept;

} // namespace billing::psps::kvitum
