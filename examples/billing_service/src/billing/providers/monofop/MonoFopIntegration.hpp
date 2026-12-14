#pragma once

#include "billing/providers/ProviderIntegration.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::monofop
{

/// MonoFop (CastaPay): Monobank acquiring on a FOP merchant account, whose invoices CastaPay creates for us
/// (today's MonoFopPp, docs/source-notes/mono-fop.md). Deposits only; the rest is ProviderIntegration's
/// refusal, as today's empty answers. Its webhook is billing/providers/monofop/MonoFopWebhooks.
///
/// TODO(billing): requestDepositDirect (MonoFopPp.cpp:277-437), creating the invoice at Monobank itself
/// (POST <merchant API>/invoice/create with X-Token: amount in minor units, ccy, redirectUrl, webhookUrl,
/// merchantPaymInfo {reference: our uuid, destination, basketOrder}), is never called today and is not ported;
/// as written it always fails (bugs #9-#11). Port it from there if CastaPay goes away.
/// TODO(billing): MonoFop is archived (V1.267) but nothing refuses its deposits (bug #16); kept.
class MonoFopIntegration : public billing::ProviderIntegration
{
public:
  explicit MonoFopIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's requestDeposit (MonoFopPp.cpp:439-604): the amount plus the fee, in the base currency, as a
  /// form to CastaPay, which answers the Monobank invoice page.
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  billing::Billing& billing_;
};

} // namespace billing::providers::monofop
