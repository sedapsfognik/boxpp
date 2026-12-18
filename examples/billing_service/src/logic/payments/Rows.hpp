#pragma once

#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/types/Cents.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"
#include "generated/cpp/types/PspPayload.hpp"
#include "generated/cpp/types/PspTxId.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::payments
{

// Building status rows. A provider's next row is usually its previous row with another type and a
// few fields changed: take getNextRowFields(previous, type), change what differs (C++20 designated
// fields), then getNewRow(fields).

/// The previous row's fields for the next row of the same payment: same uuid, player, money config,
/// amount, fee, tax, provider and payment method, the new type; no request, response, provider id,
/// resolution or comment (today's rows carry those only when the step sets them).
NewPaymentTransactionData::Fields getNextRowFields(const PaymentTransactionData& previous, billing_api::TransactionType type) noexcept;

/// The row the fields make, or Internal when they break the model (a bug).
boxpp::ServiceResult<NewPaymentTransactionData> getNewRow(const NewPaymentTransactionData::Fields& fields) noexcept;

/// Strong values from raw ones, for the fields above: std::nullopt when the type refuses the value.
std::optional<billing_api::Cents> getCents(std::int64_t value) noexcept;
std::optional<billing_api::CentsOrZero> getCentsOrZero(std::int64_t value) noexcept;
/// Text for a request or response column. TODO(billing): today's columns are TEXT without a limit;
/// PspPayload holds 1 MiB, longer text is cut there with a marker.
billing_api::PspPayload getPayload(const std::string& text) noexcept;
std::optional<billing_api::PspTxId> getPspTxId(const std::string& text) noexcept;

} // namespace billing::payments
