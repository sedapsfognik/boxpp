#pragma once

#include "billing/providers/ProviderIntegration.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::house
{

/// Provider 7 "Internal" (today's InternalPp): an in-house manual provider with no external call. A deposit
/// is approved by staff (InternalWebhooks); a withdrawal is recorded as paid when it is approved and paid to
/// the player's card outside billing, in hryvnias.
class InternalIntegration : public ProviderIntegration
{
public:
  explicit InternalIntegration(Billing& billing) noexcept;

  billing_api::PspId provider() const noexcept override;

  /// Today's InternalPp::requestDeposit (InternalPp.cpp:158-222): the link-generated row, no link.
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's InternalPp::approveWithdrawalByPrm (InternalPp.cpp:23-151), which finalizeWithdrawalApproval
  /// calls for this provider (WithdrawalAPI.cpp:1570-1604).
  Outcome<ProviderAnswer> approveWithdrawalByPrm(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  Billing& billing_;
};

} // namespace billing::providers::house
