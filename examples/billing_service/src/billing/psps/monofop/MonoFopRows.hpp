#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::psps::monofop
{

/// Today's depositCurrencyConversionFail lambda, written three times in MonoFopPp.cpp (:136-169, :291-324,
/// :454-487; bug #18): a DepositCurrencyConversionFailed row of the payment (`previous` gives its uuid and
/// player) with the funds that failed to convert, no fee and no payment method, `request` and `errorText` as
/// its request and response, in the caller's transaction. No balance effect (DepositCurrencyConversionFail).
boxpp::ServiceResult<PaymentTransactionData> recordConversionFailure(BillingTx& tx,
                                                                     const BillingSettings& settings,
                                                                     const PaymentTransactionData& previous,
                                                                     billing_api::MoneyType moneyType,
                                                                     billing_api::Currency currency,
                                                                     std::int64_t cents,
                                                                     const std::optional<std::string>& request,
                                                                     const std::string& errorText) noexcept;

} // namespace billing::psps::monofop
