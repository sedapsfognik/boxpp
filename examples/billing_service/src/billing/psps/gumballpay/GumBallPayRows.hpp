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

namespace billing::psps::gumballpay
{

/// Today's depositCurrencyConversionFail lambdas (GumBallPayPp.cpp:75-108, 584-613): a
/// DepositCurrencyConversionFailed row of the payment (`previous` gives its uuid and player) with the funds
/// that failed to convert, no fee and no payment method, the given request, response and provider id, in
/// the caller's transaction. No balance effect.
boxpp::ServiceResult<PaymentTransactionData> recordConversionFailure(BillingTx& tx,
                                                                     const BillingSettings& settings,
                                                                     const PaymentTransactionData& previous,
                                                                     billing_api::MoneyType moneyType,
                                                                     billing_api::Currency currency,
                                                                     std::int64_t cents,
                                                                     const std::optional<std::string>& request,
                                                                     const std::string& response,
                                                                     const std::optional<std::string>& pspOrderId) noexcept;

} // namespace billing::psps::gumballpay
