#include "psps/kvitum/KvitumWebhooks.hpp"

#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/kvitum/KvitumAmounts.hpp"
#include "psps/kvitum/KvitumConversionFailure.hpp"
#include "psps/kvitum/KvitumCurrencies.hpp"
#include "psps/kvitum/KvitumStatuses.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>
#include <map>
#include <string>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::kvitum
{

namespace
{

/// What one callback did once its transaction committed: std::nullopt, answered 200; or a boxpp::ServiceError to
/// answer although its row was recorded (a failed conversion, as today).
using Settled = boxpp::ServiceResult<std::optional<boxpp::ServiceError>>;

/// The decoded form as today's handler held it (a JSON object of strings), for the rows' response column.
/// TODO(billing): today's dump() throws on text that isn't UTF-8 (a 500); here it is replaced.
std::string getCallbackJson(const std::map<std::string, std::string>& fields) noexcept
{
  const nlohmann::json object(fields);
  return object.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::optional<boxpp::ServiceError> balanceUpdated(BillingTx& tx,
                                                  const BillingSettings& settings,
                                                  const PaymentTransactionData& row,
                                                  billing_api::UpdateBalanceReason reason,
                                                  const std::optional<FundsOrZero>& delta) noexcept
{
  const boxpp::CreateResult<BalanceUpdated> event = BalanceUpdatedValidator::create({
    .player_id        = row.player_id(),
    .reason           = reason,
    .transaction_uuid = row.uuid(),
    .psp_id           = billing_api::PspId::Kvitum,
    .delta            = delta,
    .bonuses_updated  = reason == billing_api::UpdateBalanceReason::DepositApproveByPp,
  });

  if (!event.model)
  {
    return internal("BalanceUpdated: " + event.error.value_or(""));
  }

  return events::balanceUpdated(tx, settings, *event.model);
}

/// The callback's row: `previous` with the new type, the credited (or declined) amount in the base
/// currency, the fee of the latest row, our own uuid as the provider's id and the callback as the answer.
boxpp::ServiceResult<PaymentTransactionData> recordCallback(BillingTx& tx,
                                                            BillingService& billing,
                                                            const PaymentTransactionData& previous,
                                                            billing_api::TransactionType type,
                                                            std::int64_t delta,
                                                            const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                            const std::string& orderId,
                                                            const std::string& callback) noexcept
{
  const std::optional<billing_api::Cents> amount = payments::getCents(delta);
  if (!amount)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(internal("a Kvitum delta is not Cents: " + std::to_string(delta)));
  }

  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(previous, type);
  fields.currency_id                       = billing.getExchange().getBaseCurrency();
  fields.amount                            = *amount;
  fields.psp_id                            = billing_api::PspId::Kvitum;
  fields.player_payment_method_id          = method;
  // TODO(billing): the provider's id column holds our own uuid; Kvitum's payment_id is only in the stored
  // callback (bug 9); kept. Today: KvitumPp.cpp:139, 191.
  fields.psp_transaction_id                                 = payments::getPspTxId(orderId);
  fields.psp_response                                       = payments::getPayload(callback);
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  if (type != billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return payments::record(tx, billing.getSettings(), *row.value);
  }

  return payments::record(tx,
                          billing.getSettings(),
                          *row.value,
                          [](const PaymentTransactionData& stored)
                          {
                            return ledger::depositApproved(stored, stored.amount().value());
                          });
}

Settled settle(BillingTx& tx,
               BillingService& billing,
               const KvitumDepositCallback& callback,
               const std::map<std::string, std::string>& fields,
               const boxpp::Uuid& uuid,
               const std::string& orderId) noexcept
{
  // TODO(billing): no filter on the provider or the payment's kind: a Kvitum callback acts on any payment
  // with this uuid (bug 2); kept. Today: KvitumPp.cpp:43-56.
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(uuid);
  if (!latestRowLocked.ok())
  {
    return Settled::ofError(boxpp::errorOf(latestRowLocked));
  }

  if (!*latestRowLocked.value)
  {
    return Settled::ofError(badRequest("No transaction found by uuid: " + orderId));
  }

  const PaymentTransactionData& previous = **latestRowLocked.value;
  // TODO(billing): the only duplicate guard is "the latest row isn't approved": a success after a decline
  // credits, and a repeated success answers 400, which Kvitum may retry (bugs 4, 11); kept (the lock above
  // is the one change: two concurrent successes no longer both credit). Today: KvitumPp.cpp:66-69.
  if (previous.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return Settled::ofError(badRequest("transaction is already finished"));
  }

  // Payers can change the amount on the page (card_uah, privatbank_uah), so what was paid is credited:
  // client_price in ps_currency, in the payment's money type (KvitumPp.cpp:71-76).
  const std::optional<billing_api::Currency> currencyOfCodeText = getCurrencyOfCodeText(callback.ps_currency().value_or(""));
  if (!currencyOfCodeText)
  {
    return Settled::ofError(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, "No currency exists for this Kvitum code"));
  }

  const std::string clientPrice               = callback.client_price().value_or("");
  const std::optional<std::int64_t> paidCents = getPaidCents(clientPrice);
  if (!paidCents)
  {
    // TODO(billing): today boost::bad_lexical_cast, a 500 on every retry (bug 3); kept as Internal.
    return Settled::ofError(internal("bad lexical cast: client_price " + clientPrice));
  }

  const std::string callbackJson = getCallbackJson(fields);
  // TODO(billing): the exchange rate may be fetched while the payment's row is locked (UAH's fixed rate
  // needs no call).
  const boxpp::ServiceResult<std::int64_t> base = billing.getExchange().toBase(*paidCents, *currencyOfCodeText);
  if (!base.ok())
  {
    // TODO(billing): every retry of this callback records another DepositCurrencyConversionFailed row and
    // answers 500; the deposit stays pending (bug 14); kept. Today: KvitumPp.cpp:118-123.
    const std::string text = "to base currency funds: " + base.error->message();

    const boxpp::ServiceResult<PaymentTransactionData> recorded =
      recordConversionFailure(tx, billing.getSettings(), previous, *currencyOfCodeText, *paidCents, callbackJson, text);

    if (!recorded.ok())
    {
      return Settled::ofError(*recorded.error);
    }

    return Settled::of(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, text));
  }

  // TODO(billing): the fee is the latest row's, which is 0 when that row is a failed conversion (today a
  // NULL read as a value, bug 16); kept. Today: KvitumPp.cpp:125-126.
  const std::int64_t delta                          = *base.value - previous.fee().value();
  const billing_api::TransactionType depositRowType = getDepositRowType(callback.status().value_or(""));

  if (depositRowType == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider)
  {
    const boxpp::ServiceResult<PaymentTransactionData> declined =
      recordCallback(tx, billing, previous, depositRowType, delta, std::nullopt, orderId, callbackJson);

    if (!declined.ok())
    {
      return Settled::ofError(*declined.error);
    }

    if (const std::optional<boxpp::ServiceError> notified =
          balanceUpdated(tx, billing.getSettings(), *declined.value, billing_api::UpdateBalanceReason::DepositDeclineByPp, std::nullopt))
    {
      return Settled::ofError(*notified);
    }

    return Settled::of(std::nullopt);
  }

  // TODO(billing): a payer who paid less than the fee gives a negative delta, which today's balance code
  // refuses with a logic_error: a 500 on every retry (bug 5); kept as Internal. Today: BalanceController.cpp:1037-1040.
  if (delta < 0)
  {
    return Settled::ofError(internal("negative deposit delta: " + std::to_string(delta)));
  }

  const boxpp::CreateResult<NewPlayerPaymentMethodData> method = NewPlayerPaymentMethodDataValidator::create({
    .player_id       = previous.player_id(),
    .psp_id          = billing_api::PspId::Kvitum,
    .data            = payments::getPayload(""),
    .payment_account = std::nullopt,
  });

  if (!method.model)
  {
    return Settled::ofError(internal("NewPlayerPaymentMethodData: " + method.error.value_or("")));
  }

  const boxpp::StorageResult<PlayerPaymentMethodData> saved = tx.savePaymentMethod(*method.model);
  if (!saved.ok())
  {
    return Settled::ofError(boxpp::errorOf(saved));
  }

  const boxpp::ServiceResult<PaymentTransactionData> approved =
    recordCallback(tx, billing, previous, depositRowType, delta, saved.value->id(), orderId, callbackJson);

  if (!approved.ok())
  {
    return Settled::ofError(*approved.error);
  }

  const std::optional<billing_api::CentsOrZero> credited = payments::getCentsOrZero(delta);
  if (!credited)
  {
    return Settled::ofError(internal("a Kvitum delta is not CentsOrZero: " + std::to_string(delta)));
  }

  const boxpp::CreateResult<FundsOrZero> funds = FundsOrZeroValidator::create({
    .money_type_id = approved.value->money_type_id(),
    .currency_id   = approved.value->currency_id(),
    .amount        = *credited,
  });

  if (!funds.model)
  {
    return Settled::ofError(internal("FundsOrZero: " + funds.error.value_or("")));
  }

  if (const std::optional<boxpp::ServiceError> notified =
        balanceUpdated(tx, billing.getSettings(), *approved.value, billing_api::UpdateBalanceReason::DepositApproveByPp, *funds.model))
  {
    return Settled::ofError(*notified);
  }

  return Settled::of(std::nullopt);
}

} // namespace

std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing,
                                                         const KvitumDepositCallback& callback,
                                                         const std::map<std::string, std::string>& fields,
                                                         const boxpp::Uuid& uuid) noexcept
{
  const std::string orderId = callback.shop_order_id().value_or("");

  const Settled settled = billing.getStorage().write<std::optional<boxpp::ServiceError>>(
    [&](BillingTx& tx) -> Settled
    {
      return settle(tx, billing, callback, fields, uuid, orderId);
    });

  if (!settled.ok())
  {
    return settled.error;
  }

  return *settled.value;
}

} // namespace billing::psps::kvitum
