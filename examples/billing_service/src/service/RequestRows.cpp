#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/withdrawals/WithdrawalNotices.hpp"
#include "generated/cpp/enums/MoneyTypeConversions.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <boxpp/types/UuidGeneration.hpp>
#include <spdlog/spdlog.h>

namespace billing::withdrawals
{

namespace
{

// Why the ledger refused a closed request's hold: the closing row's response (withdrawals/RefusedHold).
std::string getRefusal(const PaymentTransactionData& closed) noexcept
{
  return closed.psp_response() ? std::string(closed.psp_response()->value()) : std::string("refused by the ledger");
}

boxpp::ServiceResult<NewPaymentTransactionData> requestRow(const boxpp::Uuid& uuid,
                                                           billing_api::TransactionType type,
                                                           const billing_api::PlayerId& player,
                                                           const MoneyConfig& moneyConfig,
                                                           std::int64_t amount,
                                                           billing_api::PspId psp,
                                                           const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                           const std::string& storedRequest,
                                                           const std::optional<std::string>& response) noexcept
{
  const std::optional<billing_api::Cents> cents      = payments::getCents(amount);
  const std::optional<billing_api::CentsOrZero> zero = payments::getCentsOrZero(0);
  if (!cents || !zero)
  {
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(internal("a withdrawal request's amount is not cents"));
  }

  // Request rows carry no fee or tax (today's TransactionParams leave them unset): the amount is gross.
  return payments::getNewRow(NewPaymentTransactionData::Fields{
    .uuid                     = uuid,
    .player_id                = player,
    .type_id                  = type,
    .money_type_id            = moneyConfig.money_type_id(),
    .currency_id              = moneyConfig.currency_id(),
    .amount                   = *cents,
    .fee                      = *zero,
    .country_tax              = *zero,
    .resolution_id            = std::nullopt,
    .psp_id                   = psp,
    .player_payment_method_id = method,
    .psp_transaction_id       = std::nullopt,
    .request_to_psp           = payments::getPayload(storedRequest),
    .psp_response             = response ? std::optional<billing_api::PspPayload>(payments::getPayload(*response)) : std::nullopt,
    .commentary               = std::nullopt,
  });
}

} // namespace

} // namespace billing::withdrawals

boxpp::ServiceResult<PaymentTransactionData> BillingService::recordWithdrawalLimitFailure(const billing::BillingStorage& storage,
                                                                                          const BillingSettings& settings,
                                                                                          const billing_api::PlayerId& player,
                                                                                          const MoneyConfig& moneyConfig,
                                                                                          std::int64_t amount,
                                                                                          billing_api::PspId psp,
                                                                                          const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                                                          const std::string& storedRequest,
                                                                                          const std::string& description) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> row = billing::withdrawals::requestRow(boxpp::generateUuid(),
                                                                                               billing_api::TransactionType::WithdrawalRequestedByPlayerFailed,
                                                                                               player,
                                                                                               moneyConfig,
                                                                                               amount,
                                                                                               psp,
                                                                                               method,
                                                                                               storedRequest,
                                                                                               description);

  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  // WithdrawalRequestedByPlayerFail (reason 42) moves no money.
  return storage.write<PaymentTransactionData>(
    [&settings, &row](billing::BillingTx& tx)
    {
      return billing::payments::record(tx, settings, *row.value);
    });
}

boxpp::ServiceResult<PaymentTransactionData> BillingService::recordWithdrawalRequest(const billing::BillingStorage& storage,
                                                                                     const BillingSettings& settings,
                                                                                     const boxpp::Uuid& uuid,
                                                                                     const billing_api::PlayerId& player,
                                                                                     const MoneyConfig& moneyConfig,
                                                                                     std::int64_t amount,
                                                                                     billing_api::PspId psp,
                                                                                     const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                                                     const std::string& storedRequest,
                                                                                     const std::optional<BalanceUpdated::Fields>& notice) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> row = billing::withdrawals::requestRow(
    uuid, billing_api::TransactionType::WithdrawalRequestedByPlayer, player, moneyConfig, amount, psp, method, storedRequest, std::nullopt);

  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  return storage.write<PaymentTransactionData>(
    [&settings, &row, &notice](billing::BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> requested = billing::payments::record(
        tx,
        settings,
        *row.value,
        [](const PaymentTransactionData& stored)
        {
          return billing::ledger::withdrawalRequested(stored, stored.amount().value() + stored.fee().value() + stored.country_tax().value());
        });

      if (!requested.ok() || !notice)
      {
        return requested;
      }

      // TODO(billing): the notice goes with the request's row, so a request the ledger then refuses was
      // announced too (today the notice followed the balance move); the apps re-read the balances.
      if (const std::optional<boxpp::ServiceError> noticed = billing::withdrawals::notifyBalanceUpdated(tx, settings, *notice))
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(*noticed);
      }

      return requested;
    });
}

std::optional<boxpp::ServiceError>
BillingService::settleWithdrawalRequest(const billing::BillingStorage& storage, const PaymentTransactionData& requested, std::int64_t available) noexcept
{
  // The hold was delivered right after the request's row committed (an at-least-once posting, written with
  // the row by recordRequest); a hold the ledger refused then has closed the request already, in the
  // refusal's transaction (BillingService::onRefused: withdrawals/RefusedHold).
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRow = storage.getLatestRow(requested.uuid());
  const bool refused = latestRow.ok() && *latestRow.value && (*latestRow.value)->type_id() == billing_api::TransactionType::WithdrawalRequestedByPlayerFailed;
  if (!refused)
  {
    // TODO(billing): review — changed from today: the balance check and the hold were synchronous; when
    // the ledger is unavailable the hold waits in the outbox (boxpp's retry job) and the request answers
    // as accepted. Should the ledger refuse it later, the withdrawal is closed then (onRefused: RefusedHold).
    return std::nullopt;
  }

  // TODO(billing): review — changed from today: today the balance check (an unlocked read, bug B6) threw
  // before any row was written; here the ledger refuses the hold atomically, after the request row was
  // committed, and the request is closed with WithdrawalRequestedByPlayerFailed on its own uuid.
  // Today: BalanceController.cpp:1114-1122.
  const std::string description = "not enough money of type " + billing_api::toStringStd(requested.money_type_id()) + ": " + std::to_string(available) +
                                  " to prepare withdraw: " + std::to_string(requested.amount().value()) +
                                  " for player: " + std::to_string(requested.player_id().value()) + " (" + billing::withdrawals::getRefusal(**latestRow.value) +
                                  ")";

  return billing::internal("BalanceController::withdrawalRequestByPlayer -> " + description);
}
