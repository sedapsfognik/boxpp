#pragma once

#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/enums/UnityFinanceInvoiceStatus.hpp"
#include "generated/cpp/enums/UnityFinancePaymentMethod.hpp"

#include <optional>

#include <boxpp/service/ServiceResult.hpp>

#include <string_view>

namespace billing::psps::unityfinance
{

// UnityFinance's words and what they mean to billing.

/// The status UnityFinance spells `text` (case-sensitive, exactly its spellings), std::nullopt for anything
/// else (today's UfPpDepositStatusTools::fromString, Invalid).
std::optional<billing_api::UnityFinanceInvoiceStatus> getInvoiceStatus(std::string_view text) noexcept;

/// The row a deposit webhook's `ik_inv_st` appends (UnityFinancePp.cpp:326-388): success approves, canceled
/// declines, on_review queues, blocked is a dispute, wait_accept and process await the fiat, expired expires
/// the link. Any other status, known or not, is a BadRequest IncorrectDepositWebhookStatus with today's text.
/// TODO(billing): blocked, wait_accept and process reuse today's DepositQueueByPp reason (ZP-4355, bug 14);
/// reasons are not stored any more, the row type says it.
boxpp::ServiceResult<billing_api::TransactionType> getDepositRowTypeOf(std::string_view status) noexcept;

/// The payment method of a deposit request's `platform` (UnityFinancePp.cpp:124-134): Apple Pay for ios,
/// macos, osx and "apple computer, inc." (case-sensitive), Google Pay for anything else or none.
billing_api::UnityFinancePaymentMethod getPaymentMethodOf(const std::optional<std::string>& platform) noexcept;

} // namespace billing::psps::unityfinance
