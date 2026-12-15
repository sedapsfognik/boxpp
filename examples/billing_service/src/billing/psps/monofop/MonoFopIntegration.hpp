#pragma once

#include "billing/psps/PspIntegration.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::monofop
{

/// MonoFop (CastaPay): Monobank acquiring on a FOP merchant account, whose invoices CastaPay creates for us
/// (today's MonoFopPp, docs/source-notes/mono-fop.md). Deposits only; the rest is PspIntegration's
/// refusal, as today's empty answers. Its webhook is CastaPay's POST /casta_pay/deposit_webhook: Monobank's
/// invoice status, signed with X-Sign (MonoFopSignature) and recorded by MonoFopWebhooks.
///
/// TODO(billing): requestDepositDirect (MonoFopPp.cpp:277-437), creating the invoice at Monobank itself
/// (POST <merchant API>/invoice/create with X-Token: amount in minor units, ccy, redirectUrl, webhookUrl,
/// merchantPaymInfo {reference: our uuid, destination, basketOrder}), is never called today and is not ported;
/// as written it always fails (bugs #9-#11). Port it from there if CastaPay goes away.
/// TODO(billing): MonoFop is archived (V1.267) but nothing refuses its deposits (bug #16); kept.
class MonoFopIntegration : public billing::PspIntegration
{
public:
  explicit MonoFopIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's requestDeposit (MonoFopPp.cpp:439-604): the amount plus the fee, in the base currency, as a
  /// form to CastaPay, which answers the Monobank invoice page.
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  /// POST /casta_pay/deposit_webhook (today's processCastaPayMonoFopDepositWebhook, DepositAPI.cpp:1316-1383):
  /// X-Sign verified over the body as received with Monobank's public key, fetched from its merchant API.
  std::optional<BillingFailure> checkDepositSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// Today's MonoFopPp::processDepositWebhook (MonoFopPp.cpp:63-270): finds the deposit by the uuid at the end
  /// of `destination`, checks the status order and appends the status's row; `success` credits the amount the
  /// player requested.
  std::optional<BillingFailure> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  billing::Billing& billing_;
};

} // namespace billing::psps::monofop
