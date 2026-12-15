#pragma once

#include "billing/psps/PspIntegration.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::fourbill
{

/// What both 4bill methods (FourBillPixIntegration, FourBillMercadoPagoIntegration) share as integrations:
/// 4bill's two webhooks, a GET to one URL per direction for either method, carrying only our uuid in the path
/// (GET /fourbill/{deposit,withdrawal}_webhook/{transaction_uuid}). The payment's rows say its method. Nothing
/// is signed: the status that counts is 4bill's answer to our authenticated /transaction/find, so there is no
/// signature to check.
class FourBillIntegration : public billing::PspIntegration
{
public:
  explicit FourBillIntegration(billing::Billing& billing) noexcept;

private:
  /// GET /fourbill/deposit_webhook/{transaction_uuid}: the uuid from the path, then recordDepositStatus.
  std::optional<BillingFailure> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  /// GET /fourbill/withdrawal_webhook/{transaction_uuid}: the uuid from the path, then recordPayoutStatus.
  std::optional<BillingFailure> withdrawalWebhook(const boxpp::HttpRequest& request) noexcept override;

  billing::Billing& billing_;
};

} // namespace billing::psps::fourbill
