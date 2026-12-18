#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/WithdrawalTypes.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <algorithm>

#include <boxpp/service/ServiceErrors.hpp>

// The player cancels their withdrawal (today's cancelWithdrawalByPlayer, WithdrawalAPI.cpp:2442-2500). TODO(billing):
// review — changed from today: the player's id comes from the path (the gateway authenticated the player); today the
// JWT named the player. TODO(billing): today a missing or non-string withdrawal_request_uuid answered 400 code 1 with
// nlohmann's text and an empty one 400 WithdrawalNoTransactionUuid; here boxpp refuses the body (400, no code).
// Today: WithdrawalAPI.cpp:2445-2449. A refusal answers 400, a database that failed 503.

boxpp::ServiceResult<void> BillingService::cancelWithdrawalByPlayer(const billing_api::PlayerId& player, const WithdrawalCancelByPlayer& request) noexcept
{
  const boxpp::Uuid& withdrawalRequestUuid = request.withdrawalRequestUuid();

  // TODO(billing): review — changed from today: the process-wide m_TransactionMutex is replaced by the
  // payment's row lock (cancelWithdrawal locks it), which also serialises replicas.
  const boxpp::ServiceResult<PaymentTransactionData> cancelled = getStorage().write<PaymentTransactionData>(
    [this, &player, &withdrawalRequestUuid](billing::BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::StorageResult<std::vector<PaymentTransactionData>> history = tx.getHistory(withdrawalRequestUuid);
      if (!history.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::asServiceError(boxpp::errorOf(history)));
      }

      const boxpp::ServiceResult<PaymentTransactionData> playerCancellableRow = getPlayerCancellableRow(player, *history.value);
      if (!playerCancellableRow.ok())
      {
        return playerCancellableRow;
      }

      return cancelWithdrawal(tx,
                              getSettings(),
                              playerCancellableRow.value->id(),
                              billing_api::TransactionType::WithdrawalCancelledByPlayer,
                              billing_api::UpdateBalanceReason::WithdrawalCancelByPlayer,
                              std::string());
    });

  return cancelled.ok() ? boxpp::ServiceResult<void>::of() : boxpp::ServiceResult<void>::ofError(as400Or503(*cancelled.error));
}

boxpp::ServiceResult<PaymentTransactionData> BillingService::getPlayerCancellableRow(const billing_api::PlayerId& player,
                                                                                     const std::vector<PaymentTransactionData>& history) noexcept
{
  // The payment's latest withdrawal row of the player; only a request still waiting may be cancelled.
  const auto latest = std::find_if(history.rbegin(),
                                   history.rend(),
                                   [&player](const PaymentTransactionData& row)
                                   {
                                     return row.playerId() == player && billing::withdrawals::isWithdrawalType(row.typeId());
                                   });

  if (latest == history.rend())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }

  if (latest->typeId() != billing_api::TransactionType::WithdrawalRequestedByPlayer)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      billing::badRequest(billing_api::DepositErrorCode::IncorrectPreviousTransactionTypeId,
                          "inappropriate previous transaction type state id: " + std::to_string(billing_api::toInt(latest->typeId()))));
  }

  return boxpp::ServiceResult<PaymentTransactionData>::of(*latest);
}
