#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/service/http/HttpRequest.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::unityfinance
{

/// UnityFinance's deposit webhook (today's POST /public/unityfinance/deposit_webhook: DepositAPI.cpp:1482-1553,
/// UnityFinancePp.cpp:209-444). The form is decoded as today (decodedBodyForm) and its signature checked over
/// every received `ik_` field; then, in one transaction with the payment locked: the payment's latest row,
/// the duplicate guard, the checkout id, the status, the paid amount in the base currency, the new row
/// (approved: a credit of the amount requested at link generation) and the player's notification; the ledger
/// posting after the commit. std::nullopt answers 200 empty.
std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept;

} // namespace billing::providers::unityfinance
