#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/providers/ProviderIntegration.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::kvitum
{

/// Kvitum (provider 10, today's KvitumPp): a hosted payment page in UAH. A deposit is a signed page URL
/// billing builds for the player's browser (no call to Kvitum); Kvitum answers with a form callback
/// (KvitumWebhooks). Deposits only: withdrawals and PRM approvals are the base class's refusals (today's
/// stubs answer an empty object, KvitumPp.cpp:28-36, 467-477).
/// TODO(billing): Kvitum is archived (V1.284), yet today's deposit path doesn't check it (bug 13); the
/// core's check, if any, decides. Today: DepositAPI.cpp:314-511.
class KvitumIntegration : public ProviderIntegration
{
public:
  explicit KvitumIntegration(Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's KvitumPp::requestDeposit (KvitumPp.cpp:210-348): converts the request to UAH, adds the fee,
  /// signs the page URL and records DepositLinkGeneratedByPaymentProvider with the URL as the request and
  /// the fee in the base currency. A failed conversion records DepositCurrencyConversionFailed and answers
  /// Internal DepositCurrencyConversionFailed; whatever today's code throws is Internal
  /// DepositPreparationFailed with no row (the core records it).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  Billing& billing_;
};

} // namespace billing::providers::kvitum
