#pragma once

#include "billing/psps/PspIntegration.hpp"

class BillingService;

namespace billing::psps::house
{

/// Provider 12 "InternalCrypto" (today's InternalCryptoPp): a manual crypto payout with no external call, in
/// the base currency, recorded as paid when it is approved. Inactive and archived since V1.297, its paths
/// still reachable.
class InternalCryptoIntegration : public PspIntegration
{
public:
  explicit InternalCryptoIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's InternalCryptoPp::requestDeposit (InternalCryptoPp.cpp:105-112): the ids, nothing written.
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

  /// Today's InternalCryptoPp::approveWithdrawalByPrm (InternalCryptoPp.cpp:21-98), which
  /// finalizeWithdrawalApproval calls for this provider (WithdrawalAPI.cpp:1606-1641).
  boxpp::ServiceResult<PspAnswer> approveWithdrawalByPrm(BillingTx& tx, const WithdrawalContext& context) noexcept override;

private:
  BillingService& billing_;
};

} // namespace billing::psps::house
