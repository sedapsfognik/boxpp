#include "billing/withdrawals/CancelByPlayer.hpp"

#include "BillingService.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/CancelWithdrawal.hpp"
#include "billing/withdrawals/WithdrawalTypes.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"

namespace billing::withdrawals
{

std::optional<boxpp::ServiceError>
cancelWithdrawalByPlayer(const BillingService& billing, const billing_api::PlayerId& player, const WithdrawalCancelByPlayer& request) noexcept
{
  // TODO(billing): review — changed from today: the player's id comes from the path (the gateway
  // authenticated the player). Today the JWT named the player.
  // TODO(billing): today a missing or non-string withdrawal_request_uuid answered 400 code 1 with
  // nlohmann's text and an empty one 400 WithdrawalNoTransactionUuid; here boxpp refuses the body (400,
  // no code). Today: WithdrawalAPI.cpp:2445-2449.
  const boxpp::Uuid& uuid = request.withdrawal_request_uuid();
  // TODO(billing): review — changed from today: the process-wide m_TransactionMutex is replaced by the
  // payment's row lock (cancelWithdrawal locks it), which also serialises replicas.
  const boxpp::ServiceResult<PaymentTransactionData> cancelled = billing.storage().write<PaymentTransactionData>(
    [&billing, &player, &uuid](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = tx.history(uuid);
      if (!rows.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(rows));
      }

      const PaymentTransactionData* latest = nullptr;
      for (const PaymentTransactionData& row : *rows.value)
      {
        if (row.player_id() == player && isWithdrawalType(row.type_id()))
        {
          latest = &row;
        }
      }

      if (!latest)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      if (latest->type_id() != billing_api::TransactionType::WithdrawalRequestedByPlayer)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          badRequest(billing_api::DepositErrorCode::IncorrectPreviousTransactionTypeId,
                     "inappropriate previous transaction type state id: " + std::to_string(billing_api::toInt(latest->type_id()))));
      }

      return cancelWithdrawal(tx,
                              billing.settings(),
                              latest->id(),
                              billing_api::TransactionType::WithdrawalCancelledByPlayer,
                              billing_api::UpdateBalanceReason::WithdrawalCancelByPlayer,
                              std::string());
    });

  if (!cancelled.ok())
  {
    return cancelled.error;
  }

  return std::nullopt;
}

} // namespace billing::withdrawals
