#pragma once

#include "billing/providers/ProviderIntegration.hpp"

#include <memory>

namespace billing
{
class Billing;
} // namespace billing

namespace billing_api
{
class InsideExApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::providers::insideex
{

/// InsideEx (provider 15, today's InsideExPp): ARS pay links for deposits and ARS payouts to the player's
/// card-number field, both through its merchant API (clients/InsideExApi.yaml, x-api-key). The callbacks
/// are InsideExWebhooks. Deactivated and archived since V1.304 (superseded by FourBillARS); ported as it is.
/// approveWithdrawalByPrm and approveDepositByPrm are today's stubs answering {}: here the defaults refuse.
/// TODO(billing): today's stubs return an empty object; nothing dispatches to them for InsideEx. Today:
/// InsideExPp.cpp:64-73.
class InsideExIntegration : public billing::ProviderIntegration
{
public:
  explicit InsideExIntegration(billing::Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's InsideExPp::requestDeposit (InsideExPp.cpp:75-268).
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's InsideExPp::requestWithdrawal (InsideExPp.cpp:697-856), inside the approval's transaction.
  Outcome<ProviderAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  billing::Billing& billing_;
  /// Null when billing has no InsideEx settings: every payment is then refused.
  std::shared_ptr<billing_api::InsideExApiApiClient> api_;
};

} // namespace billing::providers::insideex
