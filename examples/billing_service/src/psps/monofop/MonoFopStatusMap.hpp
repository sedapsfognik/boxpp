#pragma once

#include "generated/cpp/enums/TransactionType.hpp"

#include <optional>

#include <string_view>

namespace billing::psps::monofop
{

// MonoFop's webhook statuses as payment rows (today's monoFopStatusToTransactionType and
// isTrueDepositStatusOrder, MonoFopPp.cpp:680-728).

/// The row a Monobank invoice status writes: created → DepositWebhookAwaitFiatSent, processing →
/// DepositWebhookAwaitFiatReceived, hold and reversed → DepositWebhookDispute, success → Approved,
/// failure → Declined, expired → DepositLinkExpired; any other text → std::nullopt (today's Invalid).
std::optional<billing_api::TransactionType> getTransactionType(std::string_view status) noexcept;

/// Whether a row of `next` may follow the payment's latest row `previous` (today's strict table, which is
/// also the duplicate guard: a repeated status is refused). TODO(billing): too strict (bug #3): success right
/// after created, expired after created, failure right after the link, hold → success and reversed after
/// success are all refused, so a paid deposit can be refused and a refund never recorded; kept.
/// TODO(billing): an unknown status (`next` std::nullopt, today's Invalid) passes (bug #4); kept, the webhook
/// then fails.
bool isTrueDepositStatusOrder(billing_api::TransactionType previous, const std::optional<billing_api::TransactionType>& next) noexcept;

} // namespace billing::psps::monofop
