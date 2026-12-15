#include "billing/withdrawals/RequestRows.hpp"

#include "BillingService.hpp"
#include "billing/core/Failures.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/withdrawals/WithdrawalNotices.hpp"
#include "generated/cpp/enums/MoneyTypeConversions.hpp"
#include "generated/cpp/enums/PostingVerdict.hpp"

#include <boxpp/types/UuidGeneration.hpp>
#include <spdlog/spdlog.h>

namespace billing::withdrawals
{

namespace
{

boxpp::Outcome<NewPaymentTransactionData> requestRow(const boxpp::Uuid& uuid,
                                                     billing_api::TransactionType type,
                                                     const billing_api::PlayerId& player,
                                                     const MoneyConfig& moneyConfig,
                                                     std::int64_t amount,
                                                     billing_api::PspId psp,
                                                     const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                     const std::string& storedRequest,
                                                     const std::optional<std::string>& response) noexcept
{
  const std::optional<billing_api::Cents> cents      = payments::cents(amount);
  const std::optional<billing_api::CentsOrZero> zero = payments::centsOrZero(0);
  if (!cents || !zero)
  {
    return boxpp::Outcome<NewPaymentTransactionData>::fail(internal("a withdrawal request's amount is not cents"));
  }
  // Request rows carry no fee or tax (today's TransactionParams leave them unset): the amount is gross.
  return payments::newRow(NewPaymentTransactionData::Fields{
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
    .request_to_psp           = payments::payload(storedRequest),
    .psp_response             = response ? std::optional<billing_api::PspPayload>(payments::payload(*response)) : std::nullopt,
    .commentary               = std::nullopt,
  });
}

} // namespace

boxpp::Outcome<PaymentTransactionData> recordLimitFailure(const BillingService& billing,
                                                          const billing_api::PlayerId& player,
                                                          const MoneyConfig& moneyConfig,
                                                          std::int64_t amount,
                                                          billing_api::PspId psp,
                                                          const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                          const std::string& storedRequest,
                                                          const std::string& description) noexcept
{
  const boxpp::Outcome<NewPaymentTransactionData> row = requestRow(boxpp::generateUuid(),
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
    return boxpp::Outcome<PaymentTransactionData>::fail(*row.failure);
  }
  // WithdrawalRequestedByPlayerFail (reason 42) moves no money.
  return billing.storage().write<PaymentTransactionData>(
    [&billing, &row](BillingTx& tx)
    {
      return payments::record(tx, billing.serviceSettings(), *row.value);
    });
}

boxpp::Outcome<PaymentTransactionData> recordRequest(const BillingService& billing,
                                                     const boxpp::Uuid& uuid,
                                                     const billing_api::PlayerId& player,
                                                     const MoneyConfig& moneyConfig,
                                                     std::int64_t amount,
                                                     billing_api::PspId psp,
                                                     const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                     const std::string& storedRequest,
                                                     const std::optional<BalanceUpdated::Fields>& notice) noexcept
{
  const boxpp::Outcome<NewPaymentTransactionData> row =
    requestRow(uuid, billing_api::TransactionType::WithdrawalRequestedByPlayer, player, moneyConfig, amount, psp, method, storedRequest, std::nullopt);
  if (!row.ok())
  {
    return boxpp::Outcome<PaymentTransactionData>::fail(*row.failure);
  }
  return billing.storage().write<PaymentTransactionData>(
    [&billing, &row, &notice](BillingTx& tx) -> boxpp::Outcome<PaymentTransactionData>
    {
      const boxpp::Outcome<PaymentTransactionData> requested =
        payments::record(tx,
                         billing.serviceSettings(),
                         *row.value,
                         [](const PaymentTransactionData& stored)
                         {
                           return ledger::withdrawalRequested(stored, stored.amount().value() + stored.fee().value() + stored.country_tax().value());
                         });
      if (!requested.ok() || !notice)
      {
        return requested;
      }
      // TODO(billing): the notice goes with the request's row, so a request the ledger then refuses was
      // announced too (today the notice followed the balance move); the apps re-read the balances.
      if (const std::optional<boxpp::Failure> noticed = notifyBalanceUpdated(tx, billing.serviceSettings(), *notice))
      {
        return boxpp::Outcome<PaymentTransactionData>::fail(*noticed);
      }
      return requested;
    });
}

std::optional<boxpp::Failure> settleRequest(const BillingService& billing, const PaymentTransactionData& requested, std::int64_t available) noexcept
{
  const PostingAnswer answer = ledger::deliverFor(billing.storage(), billing.ledger(), requested.uuid());
  if (answer.verdict() == billing_api::PostingVerdict::Unavailable)
  {
    // TODO(billing): review — changed from today: the balance check and the hold were synchronous; when
    // the ledger is unavailable the hold waits in the outbox (chron/ledger_outbox) and the request answers
    // as accepted. Should the ledger refuse it later, the withdrawal waits at WithdrawalRequestedByPlayer
    // with nothing held (docs/requests/withdrawals.md asks chron/ledger_outbox to close it).
    spdlog::warn("[billing] withdrawal {}: the ledger didn't answer; its hold waits in the outbox", requested.uuid().value());
    return std::nullopt;
  }
  if (answer.verdict() != billing_api::PostingVerdict::Refused)
  {
    return std::nullopt;
  }
  // TODO(billing): review — changed from today: today the balance check (an unlocked read, bug B6) threw
  // before any row was written; here the ledger refuses the hold atomically, after the request row was
  // committed, and the request is closed with WithdrawalRequestedByPlayerFailed on its own uuid.
  // Today: BalanceController.cpp:1114-1122.
  const std::string description = "not enough money of type " + billing_api::toStringStd(requested.money_type_id()) + ": " + std::to_string(available) +
                                  " to prepare withdraw: " + std::to_string(requested.amount().value()) +
                                  " for player: " + std::to_string(requested.player_id().value()) + " (" + answer.error().value_or("refused by the ledger") +
                                  ")";
  NewPaymentTransactionData::Fields fields            = payments::nextRowFields(requested, billing_api::TransactionType::WithdrawalRequestedByPlayerFailed);
  fields.request_to_psp                               = requested.request_to_psp();
  fields.psp_response                                 = payments::payload(description);
  const boxpp::Outcome<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return row.failure;
  }
  const boxpp::Outcome<PaymentTransactionData> closed = billing.storage().write<PaymentTransactionData>(
    [&billing, &row](BillingTx& tx)
    {
      return payments::record(tx, billing.serviceSettings(), *row.value);
    });
  if (!closed.ok())
  {
    spdlog::error("[billing] withdrawal {}: the ledger refused its hold and it can't be closed: {}", requested.uuid().value(), closed.failure->message());
  }
  return internal("BalanceController::withdrawalRequestByPlayer -> " + description);
}

} // namespace billing::withdrawals
