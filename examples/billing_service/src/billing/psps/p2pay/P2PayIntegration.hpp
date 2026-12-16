#pragma once

#include "billing/psps/PspIntegration.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"

#include <memory>

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing_api
{
class P2PayApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::psps::p2pay
{

/// P2Pay (provider 9, today's P2PayPp): a P2P exchange widget in UAH. A deposit creates a search request
/// (protocol/spec/clients/P2PayApi.yaml) and sends the player to its widget; P2Pay answers with JSON webhooks
/// signed over their `data` (P2PaySignature), recorded by P2PayWebhooks. Deposits only: withdrawals and PRM approvals are the base class's refusals
/// (today's stubs answer an empty object, P2PayPp.cpp:36-44, 447-457).
class P2PayIntegration : public PspIntegration
{
public:
  explicit P2PayIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's P2PayPp::requestDeposit (P2PayPp.cpp:46-199): converts the request to UAH, adds the fee,
  /// creates the search request and records DepositLinkGeneratedByPaymentProvider with P2Pay's id, the
  /// request and the answer, the amount converted back to the base currency and the fee in it. A failed
  /// conversion records DepositCurrencyConversionFailed and answers Internal DepositCurrencyConversionFailed;
  /// whatever today's code throws (a failed call included) is Internal DepositPreparationFailed with no row
  /// (the core records it).
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  /// POST /p2pay/deposit_webhook (today's AccountAPI::processP2PayDepositWebhook): the body JSON
  /// {"data": "<JSON text>", "signature": "<base64 DER ECDSA>"}, the signature verified over `data` exactly as
  /// received with P2Pay's public key.
  std::optional<boxpp::ServiceError> checkDepositSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// Today's P2PayPp::processDepositWebhook: the row the signed `data`'s status records for the payment
  /// P2Pay's id (searchRequestId) names.
  std::optional<boxpp::ServiceError> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  BillingService& billing_;
  /// Null when P2Pay has no settings (every deposit is refused).
  std::shared_ptr<billing_api::P2PayApiApiClient> client_;
};

} // namespace billing::psps::p2pay
