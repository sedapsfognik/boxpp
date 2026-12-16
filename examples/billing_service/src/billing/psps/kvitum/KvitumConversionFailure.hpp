#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <cstdint>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::psps::kvitum
{

/// Today's depositCurrencyConversionFail lambda (KvitumPp.cpp:225-258 and 82-115): a
/// DepositCurrencyConversionFailed row of the payment `previous` belongs to, in `tx`, for the funds that
/// failed to convert (`cents` of `currency`, in the payment's money type), with no fee, `request` as what
/// was sent and the error text as the answer. No balance effect (reason DepositCurrencyConversionFail).
/// TODO(billing): copied in every provider today (bug 19) and here once per provider; belongs in
/// billing/payments (docs/requests/kvitum-p2pay.md).
boxpp::ServiceResult<PaymentTransactionData> recordConversionFailure(BillingTx& tx,
                                                                     const BillingSettings& settings,
                                                                     const PaymentTransactionData& previous,
                                                                     billing_api::Currency currency,
                                                                     std::int64_t cents,
                                                                     const std::string& request,
                                                                     const std::string& errorText) noexcept;

} // namespace billing::psps::kvitum
