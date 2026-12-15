#include "billing/providers/house/InternalCryptoIntegration.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/providers/house/ManualPayout.hpp"
#include "generated/cpp/models/DepositStartedValidator.hpp"

namespace billing::providers::house
{

InternalCryptoIntegration::InternalCryptoIntegration(Billing& billing) noexcept : billing_(billing)
{
}

billing_api::PspId InternalCryptoIntegration::provider() const noexcept
{
  return billing_api::PspId::InternalCrypto;
}

Outcome<DepositStarted> InternalCryptoIntegration::requestDeposit(const DepositContext& context) noexcept
{
  // TODO(billing): nothing is written and nothing ever approves it: the deposit stays Requested for good
  // (bug B40); kept. Today: InternalCryptoPp.cpp:105-112.
  return Outcome<DepositStarted>::of(expectValid(DepositStartedValidator::create(DepositStarted::Fields{
                                                   .transaction_uuid = context.transaction_uuid(),
                                                   .url              = std::nullopt,
                                                   .transaction_id   = context.requested_row_id(),
                                                 }),
                                                 "DepositStarted"));
}

Outcome<ProviderAnswer> InternalCryptoIntegration::approveWithdrawalByPrm(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  // Today's card number without spaces is computed and never used (InternalCryptoPp.cpp:28-29): not ported.
  if (const std::optional<BillingFailure> refused = checkProviderCurrency(
        tx, billing_api::PspId::InternalCrypto, billing_.settings().base_currency(), "no payment provider currency match for player's withdrawal currency"))
  {
    return Outcome<ProviderAnswer>::fail(*refused);
  }
  // TODO(billing): no conversion and no check that the request is in the base currency (only the provider's
  // currencies are checked): the payout is the original request's amount as it is, as today.
  // Today: InternalCryptoPp.cpp:36-86.
  return recordManualPayout(tx, billing_.settings(), context, billing_api::PspId::InternalCrypto, std::nullopt);
}

} // namespace billing::providers::house
