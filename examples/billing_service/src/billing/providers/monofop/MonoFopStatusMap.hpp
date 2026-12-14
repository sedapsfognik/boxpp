#pragma once

#include "generated/cpp/enums/TransactionType.hpp"

#include <string_view>

namespace billing::providers::monofop
{

// MonoFop's webhook statuses as payment rows (today's monoFopStatusToTransactionType and
// isTrueDepositStatusOrder, MonoFopPp.cpp:680-728).

/// The row a Monobank invoice status writes: created → DepositWebhookAwaitFiatSent, processing →
/// DepositWebhookAwaitFiatReceived, hold and reversed → DepositWebhookDispute, success → Approved,
/// failure → Declined, expired → DepositLinkExpired; any other text → Invalid.
billing_api::TransactionType transactionTypeOf(std::string_view status) noexcept;

/// Whether a row of `next` may follow the payment's latest row `previous` (today's strict table, which is
/// also the duplicate guard: a repeated status is refused). TODO(billing): too strict (bug #3): success right
/// after created, expired after created, failure right after the link, hold → success and reversed after
/// success are all refused, so a paid deposit can be refused and a refund never recorded; kept.
/// TODO(billing): Invalid (an unknown status) passes (bug #4); kept, the webhook then fails.
bool isTrueDepositStatusOrder(billing_api::TransactionType previous, billing_api::TransactionType next) noexcept;

} // namespace billing::providers::monofop
