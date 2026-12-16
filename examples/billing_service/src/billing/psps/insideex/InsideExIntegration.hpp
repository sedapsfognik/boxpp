#pragma once

#include "billing/psps/PspIntegration.hpp"

#include <memory>

class BillingService;

namespace billing_api
{
class InsideExApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::psps::insideex
{

/// InsideEx (provider 15, today's InsideExPp): ARS pay links for deposits and ARS payouts to the player's
/// card-number field, both through its merchant API (clients/InsideExApi.yaml, x-api-key). Its callbacks
/// are signed with the API key over their `data` (InsideExSignature) and recorded by InsideExWebhooks.
/// Deactivated and archived since V1.304 (superseded by FourBillARS); ported as it is.
/// approveWithdrawalByPrm and approveDepositByPrm are today's stubs answering {}: here the defaults refuse.
/// TODO(billing): today's stubs return an empty object; nothing dispatches to them for InsideEx. Today:
/// InsideExPp.cpp:64-73.
class InsideExIntegration : public billing::PspIntegration
{
public:
  explicit InsideExIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's InsideExPp::requestDeposit (InsideExPp.cpp:75-268).
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's InsideExPp::requestWithdrawal (InsideExPp.cpp:697-856), inside the approval's transaction.
  boxpp::ServiceResult<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  /// POST /insideex/deposit_webhook (today's AccountAPI::processInsideExDepositWebhook): the envelope's
  /// callback, its `data` and `signature`, signed with the API key (InsideExPp.cpp:272-293).
  std::optional<boxpp::ServiceError> checkDepositSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// POST /insideex/withdrawal_webhook: the same check, with the same key (InsideExPp.cpp:485-499).
  std::optional<boxpp::ServiceError> checkWithdrawalSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// Today's InsideExPp::processDepositWebhook: the row for the deposit the callback's order_id names.
  std::optional<boxpp::ServiceError> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  /// Today's InsideExPp::processWithdrawalWebhook: the row for the withdrawal the callback's order_id names.
  std::optional<boxpp::ServiceError> withdrawalWebhook(const boxpp::HttpRequest& request) noexcept override;

  BillingService& billing_;
  /// Null when billing has no InsideEx settings: every payment is then refused.
  std::shared_ptr<billing_api::InsideExApiApiClient> api_;
};

} // namespace billing::psps::insideex
