#pragma once

#include "billing/psps/PspIntegration.hpp"

class BillingService;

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
  explicit FourBillIntegration(BillingService& billing) noexcept;

private:
  /// GET /fourbill/deposit_webhook/{transaction_uuid}: the uuid from the path, then recordDepositStatus.
  std::optional<boxpp::ServiceError> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  /// GET /fourbill/withdrawal_webhook/{transaction_uuid}: the uuid from the path, then recordPayoutStatus.
  std::optional<boxpp::ServiceError> withdrawalWebhook(const boxpp::HttpRequest& request) noexcept override;

  BillingService& billing_;
};

} // namespace billing::psps::fourbill
