#include "billing/payments/Recorder.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/RealIpRule.hpp"
#include "logic/withdrawals/StoredRequest.hpp"
#include "logic/withdrawals/Transitions.hpp"
#include "logic/withdrawals/WithdrawalRows.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <boxpp/service/ServiceErrors.hpp>

// PRM approves a withdrawal (today's approveWithdrawalByPrmV2, WithdrawalAPI.cpp:1688-1804): the approver's IP rule,
// the payment locked, approveLocked with the plain comment as the response; the provider's answer. The postings go
// after the commit. A refusal answers 400, a failed payout 502, a database or a service that failed 503.

boxpp::ServiceResult<PspAnswer> BillingService::approveWithdrawal(const WithdrawalApprove& request) noexcept
{
  if (const std::optional<boxpp::ServiceError> noIp = billing::withdrawals::checkRealIp(getSettings(), request.customerIp()))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(as400Or502Or503(*noIp));
  }

  // TODO(billing): today a body without withdrawal_request_uuid answered 400 WithdrawalPreparationFailed
  // "has not identifier for transaction" and an empty one 400 NoRequestedTransactionsToApproveWithdrawalByPrm;
  // here boxpp refuses the body (400, no code). Today: WithdrawalAPI.cpp:1703-1712.
  const boxpp::Uuid& withdrawalRequestUuid = request.withdrawalRequestUuid();
  const std::string response               = request.comment() ? std::string(request.comment()->value()) : std::string();

  const boxpp::ServiceResult<PspAnswer> paid = getStorage().write<PspAnswer>(
    [this, &request, &withdrawalRequestUuid, &response](billing::BillingTx& tx) -> boxpp::ServiceResult<PspAnswer>
    {
      // TODO(billing): review — changed from today: the process-wide m_TransactionMutex is replaced by the
      // payment's row lock, taken before the latest row is read (today read first, then locked).
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(withdrawalRequestUuid);
      if (!latestRowLocked.ok())
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::asServiceError(boxpp::errorOf(latestRowLocked)));
      }

      if (!*latestRowLocked.value)
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(
          billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      return approveLocked(tx,
                           getPlayers(),
                           getSettings(),
                           getIntegrations(),
                           **latestRowLocked.value,
                           response,
                           request.failFundsConversion(),
                           request.failWithdrawalPreparation());
    });

  return answered(paid, as400Or502Or503);
}
