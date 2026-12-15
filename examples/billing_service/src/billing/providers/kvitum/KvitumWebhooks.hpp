#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/service/http/HttpRequest.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::kvitum
{

// Kvitum's callbacks (today's AccountAPI::processKvitumDepositWebhook and KvitumPp::processDepositWebhook).

/// POST /kvitum/deposit_webhook (today's POST /public/kvitum/deposit_webhook), a form post, for an approval
/// and a rejection alike (callback_url = callback_rejected_url). The signature first; then, in one
/// transaction with the payment locked: the payment by shop_order_id (our uuid), the duplicate check, the paid funds
/// (client_price in ps_currency) converted to the base currency less the fee stored at link time, then
/// DepositWebhookApprovedByPaymentProvider (credits the player through the ledger) or
/// DepositWebhookDeclinedByPaymentProvider, and the player's BalanceUpdated event. The ledger posting is
/// delivered after the commit. std::nullopt: answered 200.
std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept;

} // namespace billing::providers::kvitum
