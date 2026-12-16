#pragma once

#include "billing/psps/PspIntegration.hpp"

class BillingService;

namespace billing::psps::house
{

/// Provider 7 "Internal" (today's InternalPp): an in-house manual provider with no external call. A deposit
/// is approved by staff through its webhook on the admin server (behind its API key; nothing is signed,
/// InternalWebhooks records it); a withdrawal is recorded as paid when it is approved and paid to
/// the player's card outside billing, in hryvnias.
class InternalIntegration : public PspIntegration
{
public:
  explicit InternalIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's InternalPp::requestDeposit (InternalPp.cpp:158-222): the link-generated row, no link.
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's InternalPp::approveWithdrawalByPrm (InternalPp.cpp:23-151), which finalizeWithdrawalApproval
  /// calls for this provider (WithdrawalAPI.cpp:1570-1604).
  boxpp::ServiceResult<PspAnswer> approveWithdrawalByPrm(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  /// POST /internal/deposit_webhook: the body as an InternalDepositWebhook, then InternalWebhooks'
  /// recordDepositApproval.
  std::optional<boxpp::ServiceError> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  BillingService& billing_;
};

} // namespace billing::psps::house
