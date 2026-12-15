#include "billing/providers/kvitum/KvitumWebhooks.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/Failures.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/kvitum/KvitumAmounts.hpp"
#include "billing/providers/kvitum/KvitumConversionFailure.hpp"
#include "billing/providers/kvitum/KvitumCurrencies.hpp"
#include "billing/providers/kvitum/KvitumForm.hpp"
#include "billing/providers/kvitum/KvitumSignature.hpp"
#include "billing/providers/kvitum/KvitumStatuses.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/transport/FormModel.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/providers/KvitumDepositCallbackValidator.hpp"
#include "generated/cpp/models/providers/KvitumSettings.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"

#include <cstdint>
#include <map>
#include <string>

#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::providers::kvitum
{

namespace
{

/// What one callback did once its transaction committed: std::nullopt, answered 200; or a BillingFailure to
/// answer although its row was recorded (a failed conversion, as today).
using Settled = Outcome<std::optional<BillingFailure>>;

/// The decoded form as today's handler held it (a JSON object of strings), for the rows' response column.
/// TODO(billing): today's dump() throws on text that isn't UTF-8 (a 500); here it is replaced.
std::string callbackJson(const std::map<std::string, std::string>& fields) noexcept
{
  const nlohmann::json object(fields);
  return object.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::optional<BillingFailure> balanceUpdated(BillingTx& tx,
                                             const BillingSettings& settings,
                                             const PaymentTransactionData& row,
                                             billing_api::UpdateBalanceReason reason,
                                             const std::optional<FundsOrZero>& delta) noexcept
{
  const boxpp::CreateResult<BalanceUpdated> event = BalanceUpdatedValidator::create(BalanceUpdated::Fields{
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
Outcome<PaymentTransactionData> recordCallback(BillingTx& tx,
                                               Billing& billing,
                                               const PaymentTransactionData& previous,
                                               billing_api::TransactionType type,
                                               std::int64_t delta,
                                               const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                               const std::string& orderId,
                                               const std::string& callback) noexcept
{
  const std::optional<billing_api::Cents> amount = payments::cents(delta);
  if (!amount)
  {
    return Outcome<PaymentTransactionData>::fail(internal("a Kvitum delta is not Cents: " + std::to_string(delta)));
  }
  NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, type);
  fields.currency_id                       = billing.exchange().baseCurrency();
  fields.amount                            = *amount;
  fields.psp_id                            = billing_api::PspId::Kvitum;
  fields.player_payment_method_id          = method;
  // TODO(billing): the provider's id column holds our own uuid; Kvitum's payment_id is only in the stored
  // callback (bug 9); kept. Today: KvitumPp.cpp:139, 191.
  fields.payment_provider_transaction_id       = payments::pspTxId(orderId);
  fields.payment_provider_response             = payments::payload(callback);
  const Outcome<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return Outcome<PaymentTransactionData>::fail(*row.failure);
  }
  if (type != billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return payments::record(tx, billing.settings(), *row.value);
  }
  return payments::record(tx,
                          billing.settings(),
                          *row.value,
                          [](const PaymentTransactionData& stored)
                          {
                            return ledger::depositApproved(stored, stored.amount().value());
                          });
}

Settled settle(BillingTx& tx,
               Billing& billing,
               const KvitumDepositCallback& callback,
               const std::map<std::string, std::string>& fields,
               const boxpp::Uuid& uuid,
               const std::string& orderId) noexcept
{
  // TODO(billing): no filter on the provider or the payment's kind: a Kvitum callback acts on any payment
  // with this uuid (bug 2); kept. Today: KvitumPp.cpp:43-56.
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, uuid);
  if (!latest.ok())
  {
    return Settled::fail(*latest.failure);
  }
  if (!*latest.value)
  {
    return Settled::fail(badRequest("No transaction found by uuid: " + orderId));
  }
  const PaymentTransactionData& previous = **latest.value;
  // TODO(billing): the only duplicate guard is "the latest row isn't approved": a success after a decline
  // credits, and a repeated success answers 400, which Kvitum may retry (bugs 4, 11); kept (the lock above
  // is the one change: two concurrent successes no longer both credit). Today: KvitumPp.cpp:66-69.
  if (previous.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return Settled::fail(badRequest("transaction is already finished"));
  }

  // Payers can change the amount on the page (card_uah, privatbank_uah), so what was paid is credited:
  // client_price in ps_currency, in the payment's money type (KvitumPp.cpp:71-76).
  const std::optional<billing_api::Currency> paidCurrency = currencyOfCodeText(callback.ps_currency().value_or(""));
  if (!paidCurrency)
  {
    return Settled::fail(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, "No currency exists for this Kvitum code"));
  }
  const std::string clientPrice          = callback.client_price().value_or("");
  const std::optional<std::int64_t> paid = paidCents(clientPrice);
  if (!paid)
  {
    // TODO(billing): today boost::bad_lexical_cast, a 500 on every retry (bug 3); kept as Internal.
    return Settled::fail(internal("bad lexical cast: client_price " + clientPrice));
  }
  const std::string stored = callbackJson(fields);
  // TODO(billing): the exchange rate may be fetched while the payment's row is locked (UAH's fixed rate
  // needs no call).
  const Outcome<std::int64_t> base = billing.exchange().toBase(*paid, *paidCurrency);
  if (!base.ok())
  {
    // TODO(billing): every retry of this callback records another DepositCurrencyConversionFailed row and
    // answers 500; the deposit stays pending (bug 14); kept. Today: KvitumPp.cpp:118-123.
    const std::string text                         = "to base currency funds: " + base.failure->description();
    const Outcome<PaymentTransactionData> recorded = recordConversionFailure(tx, billing.settings(), previous, *paidCurrency, *paid, stored, text);
    if (!recorded.ok())
    {
      return Settled::fail(*recorded.failure);
    }
    return Settled::of(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, text));
  }
  // TODO(billing): the fee is the latest row's, which is 0 when that row is a failed conversion (today a
  // NULL read as a value, bug 16); kept. Today: KvitumPp.cpp:125-126.
  const std::int64_t delta                = *base.value - previous.fee().value();
  const billing_api::TransactionType type = depositRowType(callback.status().value_or(""));

  if (type == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider)
  {
    const Outcome<PaymentTransactionData> declined = recordCallback(tx, billing, previous, type, delta, std::nullopt, orderId, stored);
    if (!declined.ok())
    {
      return Settled::fail(*declined.failure);
    }
    if (const std::optional<BillingFailure> notified =
          balanceUpdated(tx, billing.settings(), *declined.value, billing_api::UpdateBalanceReason::DepositDeclineByPp, std::nullopt))
    {
      return Settled::fail(*notified);
    }
    return Settled::of(std::nullopt);
  }

  // TODO(billing): a payer who paid less than the fee gives a negative delta, which today's balance code
  // refuses with a logic_error: a 500 on every retry (bug 5); kept as Internal. Today: BalanceController.cpp:1037-1040.
  if (delta < 0)
  {
    return Settled::fail(internal("negative deposit delta: " + std::to_string(delta)));
  }
  const boxpp::CreateResult<NewPlayerPaymentMethodData> method = NewPlayerPaymentMethodDataValidator::create(NewPlayerPaymentMethodData::Fields{
    .player_id       = previous.player_id(),
    .psp_id          = billing_api::PspId::Kvitum,
    .data            = payments::payload(""),
    .payment_account = std::nullopt,
  });
  if (!method.model)
  {
    return Settled::fail(internal("NewPlayerPaymentMethodData: " + method.error.value_or("")));
  }
  const Outcome<PlayerPaymentMethodData> saved = storage::savePaymentMethod(tx, *method.model);
  if (!saved.ok())
  {
    return Settled::fail(*saved.failure);
  }
  const Outcome<PaymentTransactionData> approved = recordCallback(tx, billing, previous, type, delta, saved.value->id(), orderId, stored);
  if (!approved.ok())
  {
    return Settled::fail(*approved.failure);
  }
  const std::optional<billing_api::CentsOrZero> credited = payments::centsOrZero(delta);
  if (!credited)
  {
    return Settled::fail(internal("a Kvitum delta is not CentsOrZero: " + std::to_string(delta)));
  }
  const boxpp::CreateResult<FundsOrZero> funds = FundsOrZeroValidator::create(FundsOrZero::Fields{
    .money_type_id = approved.value->money_type_id(),
    .currency_id   = approved.value->currency_id(),
    .amount        = *credited,
  });
  if (!funds.model)
  {
    return Settled::fail(internal("FundsOrZero: " + funds.error.value_or("")));
  }
  if (const std::optional<BillingFailure> notified =
        balanceUpdated(tx, billing.settings(), *approved.value, billing_api::UpdateBalanceReason::DepositApproveByPp, *funds.model))
  {
    return Settled::fail(*notified);
  }
  return Settled::of(std::nullopt);
}

} // namespace

std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept
{
  const std::optional<KvitumSettings>& settings = billing.settings().providers().kvitum();
  if (!settings)
  {
    return internal("Kvitum is not configured");
  }
  const std::map<std::string, std::string> fields           = callbackFields(request.body());
  const boxpp::CreateResult<KvitumDepositCallback> callback = formModel<KvitumDepositCallback, KvitumDepositCallbackValidator>(fields);
  if (!callback.model)
  {
    return badRequest("failed to read the Kvitum callback: " + callback.error.value_or(""));
  }
  // TODO(billing): review — changed from today: the payment was looked up before the signature was
  // checked, so an unsigned callback learned whether a uuid exists (bug 8); here the signature comes first
  // (billing's webhook rule), so such a callback answers "Signature check failed" whatever its uuid.
  // Today: KvitumPp.cpp:58-65.
  if (!callbackSigned(fields, settings->secret_key(), billing.settings().allow_test_mode()))
  {
    return badRequest("Signature check failed");
  }
  const std::string orderId             = callback.model->shop_order_id().value_or("");
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(orderId).value;
  if (!uuid)
  {
    return badRequest("No transaction found by uuid: " + orderId);
  }
  const Settled settled = billing.storage().write<std::optional<BillingFailure>>(
    [&](BillingTx& tx) -> Settled
    {
      return settle(tx, billing, *callback.model, fields, *uuid, orderId);
    });
  if (!settled.ok())
  {
    return settled.failure;
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), *uuid);
  return *settled.value;
}

} // namespace billing::providers::kvitum
