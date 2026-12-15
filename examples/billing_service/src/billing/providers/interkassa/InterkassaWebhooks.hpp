#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/service/http/HttpRequest.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::interkassa
{

/// Interkassa's deposit webhook (today's POST /public/interkassa/deposit_webhook: DepositAPI.cpp:1243-1314,
/// InterkassaP2PPp.cpp:222-401). The form is decoded as today (decodedBodyForm) and its signature checked over
/// every received field; then, in one transaction with the payment locked: the payment's latest row, the
/// duplicate guard, the `ua` checkout's id, the paid amount in the base currency less the latest row's fee,
/// and the new row: `success` approves and credits it, any other state declines; the player's notification;
/// the ledger posting after the commit. std::nullopt answers 200 empty.
std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept;

} // namespace billing::providers::interkassa
