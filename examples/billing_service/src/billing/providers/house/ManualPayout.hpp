#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/ProviderAnswer.hpp"
#include "generated/cpp/models/core/WithdrawalContext.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"

#include <optional>
#include <string>

namespace billing::providers::house
{

// The Internal providers' approval (InternalPp.cpp:23-151, InternalCryptoPp.cpp:21-98): no call to anyone,
// the payout recorded as done at once, inside the approval's transaction; an operator pays it outside billing.

/// The provider's currencies (its hints rows) must include `currency`: else Internal, "failed to determine
/// payment provider currencies" when it has none, `noMatch` when they don't include it.
std::optional<BillingFailure>
checkProviderCurrency(BillingTx& tx, billing_api::PspId provider, billing_api::Currency currency, const std::string& noMatch) noexcept;

/// Appends WithdrawalRequestApprovedByPaymentProvider (state only, `request` as its request) and
/// WithdrawalWebhookApprovedByPaymentProvider (the payout) for the original request's money and payment
/// method, and answers {"id": the payout row's id, "uuid": the payment's uuid}.
Outcome<ProviderAnswer> recordManualPayout(BillingTx& tx,
                                           const BillingSettings& settings,
                                           const WithdrawalContext& context,
                                           billing_api::PspId provider,
                                           const std::optional<std::string>& request) noexcept;

} // namespace billing::providers::house
