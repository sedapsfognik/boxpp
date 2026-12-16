#pragma once

#include "billing/psps/PspIntegration.hpp"

#include <memory>

class BillingService;

namespace billing_api
{
class PayplayApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::psps::payplay
{

/// Payplay (provider 16, today's PayplayPp): crypto top-ups priced in USD for deposits, USDT payouts on
/// TRC20 to the player's crypto wallet, both through its private API (clients/PayplayApi.yaml, Bearer
/// token). Its callbacks are signed with a key per direction (the Signature header, PayplaySignature) and
/// recorded by PayplayWebhooks. approveWithdrawalByPrm and approveDepositByPrm are today's
/// stubs answering {}: here the defaults refuse.
/// TODO(billing): today's stubs return an empty object; nothing dispatches to them for Payplay. Today:
/// PayplayPp.cpp:68-76.
class PayplayIntegration : public billing::PspIntegration
{
public:
  explicit PayplayIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's PayplayPp::requestDeposit (PayplayPp.cpp:78-252).
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's PayplayPp::requestWithdrawal (PayplayPp.cpp:663-825), inside the approval's transaction.
  boxpp::ServiceResult<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  /// POST /payplay/deposit_webhook (today's AccountAPI::processPayplayDepositWebhook): the body parsed with
  /// its keys in the order received, its `transaction` there, signed with the deposit key.
  std::optional<boxpp::ServiceError> checkDepositSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// POST /payplay/withdrawal_webhook: the same, signed with the withdrawal key.
  std::optional<boxpp::ServiceError> checkWithdrawalSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// Today's PayplayPp::processDepositWebhook: the top-up's row for the deposit its external_order_id names.
  std::optional<boxpp::ServiceError> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  /// Today's PayplayPp::processWithdrawalWebhook: the payout's row for the withdrawal its external_id names.
  std::optional<boxpp::ServiceError> withdrawalWebhook(const boxpp::HttpRequest& request) noexcept override;

  BillingService& billing_;
  /// Null when billing has no Payplay settings: every payment is then refused.
  std::shared_ptr<billing_api::PayplayApiApiClient> api_;
};

} // namespace billing::psps::payplay
