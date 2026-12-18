#include "psps/test/TestWebhooks.hpp"

#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/TestDepositWebhookStatusConversions.hpp"
#include "generated/cpp/enums/TestWithdrawalWebhookStatusConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/requests/TestDepositWebhookValidator.hpp"
#include "generated/cpp/models/requests/TestWithdrawalWebhookValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/test/TestRows.hpp"
#include "psps/test/TestTransitions.hpp"
#include "psps/test/TestWebhookStatuses.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace billing::psps::test
{

namespace
{

std::optional<billing_api::TransactionType> getType(const std::optional<PaymentTransactionData>& row) noexcept
{
  return row ? std::optional<billing_api::TransactionType>(row->type_id()) : std::nullopt;
}

/// The Test payment method of a player (today's PspMysqlImpl::savePaymentMethod with no account).
boxpp::ServiceResult<PlayerPaymentMethodData> getTestPaymentMethod(BillingTx& tx, const billing_api::PlayerId& player, const std::string& data) noexcept
{
  const boxpp::CreateResult<NewPlayerPaymentMethodData> method = NewPlayerPaymentMethodDataValidator::create({
    .player_id       = player,
    .psp_id          = billing_api::PspId::Test,
    .data            = payments::getPayload(data),
    .payment_account = std::nullopt,
  });

  if (!method.model)
  {
    return boxpp::ServiceResult<PlayerPaymentMethodData>::ofError(billing::internal("a Test payment method breaks its model: " + method.error.value_or("")));
  }

  return boxpp::ServiceResult<PlayerPaymentMethodData>::of(tx.savePaymentMethod(*method.model));
}

/// Funds as a notice's delta.
std::optional<FundsOrZero> getDelta(const Funds& funds) noexcept
{
  const std::optional<billing_api::CentsOrZero> amount = payments::getCentsOrZero(funds.amount().value());
  if (!amount)
  {
    return std::nullopt;
  }

  return expectValid(FundsOrZeroValidator::create({
                       .money_type_id = funds.money_type_id(),
                       .currency_id   = funds.currency_id(),
                       .amount        = *amount,
                     }),
                     "FundsOrZero");
}

/// What today's notifyBalanceUpdated got for a deposit callback: an approval its funds, a decline nothing;
/// a queue notifies no one.
std::optional<BalanceUpdated>
getDepositNotice(billing_api::TestDepositWebhookStatus status, const PaymentTransactionData& requested, const Funds& funds) noexcept
{
  if (status == billing_api::TestDepositWebhookStatus::DepositWebhookQueue)
  {
    return std::nullopt;
  }

  const bool approved                    = status == billing_api::TestDepositWebhookStatus::DepositWebhookApprove;
  const std::optional<FundsOrZero> delta = approved ? getDelta(funds) : std::nullopt;
  return expectValid(BalanceUpdatedValidator::create({
                       .player_id         = requested.player_id(),
                       .reason            = getDepositReason(status),
                       .transaction_uuid  = requested.uuid(),
                       .psp_id            = requested.psp_id(),
                       .delta             = delta,
                       .card_holder_name  = std::nullopt,
                       .phone_number      = std::nullopt,
                       .crypto_wallet     = std::nullopt,
                       .failure_reason_id = std::nullopt,
                       .resolution_id     = std::nullopt,
                       .bonuses_updated   = false,
                     }),
                     "BalanceUpdated");
}

/// The balance effect of a deposit callback's row: an approval credits the row's amount.
payments::LedgerEffect getDepositEffect(billing_api::TestDepositWebhookStatus status) noexcept
{
  if (status != billing_api::TestDepositWebhookStatus::DepositWebhookApprove)
  {
    return payments::LedgerEffect{};
  }

  return [](const PaymentTransactionData& stored)
  {
    return ledger::depositApproved(stored, stored.amount().value());
  };
}

/// The balance effect of a withdrawal callback's row: a payout of the row's amount, the amount back to
/// available on a decline, nothing for a queue. No fee and no tax (today's rows carry none).
payments::LedgerEffect getWithdrawalEffect(billing_api::TestWithdrawalWebhookStatus status) noexcept
{
  switch (status)
  {
    case billing_api::TestWithdrawalWebhookStatus::WithdrawalWebhookApprove:
      return [](const PaymentTransactionData& stored)
      {
        return ledger::withdrawalPaid(stored, stored.amount().value(), 0, 0);
      };
    case billing_api::TestWithdrawalWebhookStatus::WithdrawalWebhookDecline:
      return [](const PaymentTransactionData& stored)
      {
        return ledger::withdrawalReturned(stored, stored.amount().value(), billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp);
      };
    case billing_api::TestWithdrawalWebhookStatus::WithdrawalWebhookQueue:
      return payments::LedgerEffect{};
  }

  return payments::LedgerEffect{};
}

} // namespace

std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing, const TestDepositWebhook& body) noexcept
{
  // TODO(billing): review — changed from today: the stored response is the validated body written again
  // (funds nested under `funds`), not today's body.dump() (amount, money_type, currency at the top).
  // Today: TestsPspAPI.cpp:336.
  const std::string bodyText = getJson<TestDepositWebhook, TestDepositWebhookValidator>(body);

  const boxpp::ServiceResult<boxpp::Uuid> written = billing.getStorage().write<boxpp::Uuid>(
    [&billing, &body, &bodyText](BillingTx& tx) -> boxpp::ServiceResult<boxpp::Uuid>
    {
      // TODO(billing): the payment is found by any row's id, of any provider, and its next row is written as
      // provider Test whatever the payment's provider is (bug B1); kept. Today: TestsPspAPI.cpp:290-296.
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> rowById = tx.getRowById(body.internal_transaction_id());
      if (!rowById.ok())
      {
        return boxpp::ServiceResult<boxpp::Uuid>::ofError(boxpp::errorOf(rowById));
      }

      if (!rowById.value->has_value())
      {
        return boxpp::ServiceResult<boxpp::Uuid>::ofError(
          badRequest(billing_api::DepositErrorCode::NoRequestedTransactionsToApproveDepositWebhook, "no requested transactions to process deposit webhook"));
      }

      const PaymentTransactionData requested                            = **rowById.value;
      const std::optional<billing_api::TestDepositWebhookStatus> status = boxpp::fromInt<billing_api::TestDepositWebhookStatus>(body.status());
      if (!status)
      {
        return boxpp::ServiceResult<boxpp::Uuid>::ofError(
          badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, "incorrect deposit webhook status"));
      }

      // TODO(billing): review — changed from today: the payment is locked before its status is checked, so two
      // concurrent callbacks can't both pass (bug B9; today an unlocked read, TestsPspAPI.cpp:300).
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(requested.uuid());
      if (!latestRowLocked.ok())
      {
        return boxpp::ServiceResult<boxpp::Uuid>::ofError(boxpp::errorOf(latestRowLocked));
      }

      const billing_api::TransactionType depositRowType          = getDepositRowType(*status);
      const std::optional<billing_api::TransactionType> previous = getType(*latestRowLocked.value);
      if (!transitionAllowed(depositRowType, previous))
      {
        return boxpp::ServiceResult<boxpp::Uuid>::ofError(
          badRequest(billing_api::DepositErrorCode::IncorrectPreviousTransactionTypeId, getRefusedTransitionText(previous)));
      }

      // TODO(billing): review — changed from today: the payment method is saved in the row's transaction; today
      // before it, on its own, its errors swallowed (the row then had no method). An approval keeps
      // {"account": …}, a decline or a queue the whole body, as today. Today: TestsPspAPI.cpp:311-315, 362-363.
      const nlohmann::json account = {
        {"account", body.account().value_or("")},
      };

      const bool approved          = *status == billing_api::TestDepositWebhookStatus::DepositWebhookApprove;
      const std::string methodData = approved ? account.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) : bodyText;
      const boxpp::ServiceResult<PlayerPaymentMethodData> testPaymentMethod = getTestPaymentMethod(tx, requested.player_id(), methodData);
      if (!testPaymentMethod.ok())
      {
        return boxpp::ServiceResult<boxpp::Uuid>::ofError(*testPaymentMethod.error);
      }

      // TODO(billing): the money credited (and its money type and currency) comes from the callback's body, never
      // checked against the deposit (bug B1); kept, now that only the admin API key reaches it.
      // Today: TestsPspAPI.cpp:284-288, 321-340.
      const Funds& funds = body.funds();

      const boxpp::ServiceResult<NewPaymentTransactionData> testRow = getTestRow(requested.uuid(),
                                                                                 requested.player_id(),
                                                                                 depositRowType,
                                                                                 funds.money_type_id(),
                                                                                 funds.currency_id(),
                                                                                 funds.amount().value(),
                                                                                 testPaymentMethod.value->id(),
                                                                                 std::to_string(body.internal_transaction_id().value()),
                                                                                 std::nullopt,
                                                                                 bodyText);

      if (!testRow.ok())
      {
        return boxpp::ServiceResult<boxpp::Uuid>::ofError(*testRow.error);
      }

      const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing.getSettings(), *testRow.value, getDepositEffect(*status));
      if (!recorded.ok())
      {
        return boxpp::ServiceResult<boxpp::Uuid>::ofError(*recorded.error);
      }

      // TODO(billing): the notice names the found row's provider and the body's funds, as today (an approval
      // notifies no bonus change here, unlike the providers' webhooks). Today: TestsPspAPI.cpp:343-353, 390-400.
      if (const std::optional<BalanceUpdated> depositNotice = getDepositNotice(*status, requested, funds))
      {
        if (const std::optional<boxpp::ServiceError> notified = events::balanceUpdated(tx, billing.getSettings(), *depositNotice))
        {
          return boxpp::ServiceResult<boxpp::Uuid>::ofError(*notified);
        }
      }

      return boxpp::ServiceResult<boxpp::Uuid>::of(requested.uuid());
    });

  if (!written.ok())
  {
    return written.error;
  }

  return std::nullopt;
}

std::optional<boxpp::ServiceError> recordWithdrawalCallback(BillingService& billing, const TestWithdrawalWebhook& body) noexcept
{
  const std::optional<billing_api::TestWithdrawalWebhookStatus> status = boxpp::fromInt<billing_api::TestWithdrawalWebhookStatus>(body.status());
  if (!status)
  {
    return badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus, "incorrect withdrawal webhook status");
  }

  // TODO(billing): review — changed from today: the stored response is the validated body written again, not
  // today's body.dump(). `internal_transaction_id` is read and not used, as today. Today: TestsPspAPI.cpp:461-466, 497.
  const std::string bodyText = getJson<TestWithdrawalWebhook, TestWithdrawalWebhookValidator>(body);

  const std::optional<boxpp::ServiceError> failed = billing.getStorage().writeStatus(
    [&billing, &body, &bodyText, &status](BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      // TODO(billing): review — changed from today: the payment is locked before its status is checked (bug H8:
      // two approvals could both pay out). Today: TestsPspAPI.cpp:468-503.
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(body.withdrawal_request_uuid());
      if (!latestRowLocked.ok())
      {
        return boxpp::asServiceError(boxpp::errorOf(latestRowLocked));
      }

      const billing_api::TransactionType withdrawalRowType       = getWithdrawalRowType(*status);
      const std::optional<billing_api::TransactionType> previous = getType(*latestRowLocked.value);
      if (!transitionAllowed(withdrawalRowType, previous))
      {
        // TODO(billing): a DepositErrorCode in a withdrawal callback, as today. Today: TestsPspAPI.cpp:476.
        return badRequest(billing_api::DepositErrorCode::IncorrectPreviousTransactionTypeId, getRefusedTransitionText(previous));
      }

      // TODO(billing): player_payment_method_id = 1, hard-coded: another player's method (bug H8), and with
      // payment_transaction's foreign key the row is refused when method 1 doesn't exist; kept.
      // Today: TestsPspAPI.cpp:489, 528, 567.
      const std::optional<billing_api::PlayerPaymentMethodId> methodOne = billing_api::PlayerPaymentMethodId::create(1).value;
      // TODO(billing): the player and the money (money type, currency, amount) come from the callback's body, never
      // checked against the withdrawal's owner or amount (bug 10.1: a decline returns any amount to available);
      // kept, now that only the admin API key reaches it. Today: TestsPspAPI.cpp:461-466, 513-541.
      const Funds& funds = body.funds();

      const boxpp::ServiceResult<NewPaymentTransactionData> testRow = getTestRow(body.withdrawal_request_uuid(),
                                                                                 body.player_id(),
                                                                                 withdrawalRowType,
                                                                                 funds.money_type_id(),
                                                                                 funds.currency_id(),
                                                                                 funds.amount().value(),
                                                                                 methodOne,
                                                                                 std::string(body.external_transaction_id().value()),
                                                                                 std::string(),
                                                                                 bodyText);

      if (!testRow.ok())
      {
        return testRow.error;
      }

      // Today's withdrawal callback notifies no one (TestsPspAPI.cpp:454-611): no BalanceUpdated.
      return payments::record(tx, billing.getSettings(), *testRow.value, getWithdrawalEffect(*status)).error;
    });

  if (failed)
  {
    return failed;
  }

  // TODO(billing): the payment method (the whole body as its data) is saved after the commit, on its own, its
  // failure only logged, as today; with no account it is the player's one Test method, found again each time.
  // Today: TestsPspAPI.cpp:505-506, 544-545, 583-584.
  const std::optional<boxpp::ServiceError> saved = billing.getStorage().writeStatus(
    [&body, &bodyText](BillingTx& tx) -> std::optional<boxpp::ServiceError>
    {
      return getTestPaymentMethod(tx, body.player_id(), bodyText).error;
    });

  if (saved)
  {
    spdlog::error("[billing] test withdrawal webhook: the payment method wasn't saved: {}", saved->message());
  }

  return std::nullopt;
}

} // namespace billing::psps::test
