#pragma once

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PlayerPaymentMethodId.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

namespace billing::psps::test
{

// The status rows the Test provider writes (TestsPspAPI.cpp): provider Test, its money as
// given (the request's, the original request's or the callback body's), no fee, no tax, no resolution and
// no comment (today's TransactionParams leave them empty, so the columns take their defaults).

/// One such row, or Internal when a value breaks the row's model (a bug, or a callback's id too long).
boxpp::ServiceResult<NewPaymentTransactionData> getTestRow(const boxpp::Uuid& uuid,
                                                           const billing_api::PlayerId& player,
                                                           billing_api::TransactionType type,
                                                           billing_api::MoneyType moneyType,
                                                           billing_api::Currency currency,
                                                           std::int64_t amount,
                                                           const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                           const std::optional<std::string>& pspTransactionId,
                                                           const std::optional<std::string>& request,
                                                           const std::optional<std::string>& response) noexcept;

} // namespace billing::psps::test
