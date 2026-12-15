#include "billing/providers/interkassa/InterkassaWebhooks.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/Outcome.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/money/Amounts.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/interkassa/DecodedBodyForm.hpp"
#include "billing/providers/interkassa/InterkassaCheckouts.hpp"
#include "billing/providers/interkassa/InterkassaSignature.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/transport/FormModel.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/InterkassaInvoiceState.hpp"
#include "generated/cpp/enums/InterkassaInvoiceStateConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/providers/InterkassaDepositNotificationValidator.hpp"
#include "generated/cpp/models/providers/InterkassaSettings.hpp"

#include <cstdint>
#include <map>
#include <string>

#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::providers::interkassa
{

namespace
{

/// What the webhook's transaction did, once committed: std::nullopt, answered 200; or a BillingFailure to answer
/// although its row was recorded (a failed conversion, as today).
using Settled = Outcome<std::optional<BillingFailure>>;

/// The decoded form as today's handler held it (a JSON object of strings, keys in order), for the rows'
/// response column. TODO(billing): today's dump() throws on text that isn't UTF-8 (a 500); here it is replaced.
std::string webhookJson(const std::map<std::string, std::string>& fields) noexcept
{
  const nlohmann::json object(fields);
  return object.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// The currency Interkassa spells `text` (ISO letters, exactly), std::nullopt for anything else.
std::optional<billing_api::Currency> currencyOf(const std::string& text) noexcept
{
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(text);
  return currency && billing_api::toStringStd(*currency) == text ? currency : std::nullopt;
}

/// Whether `ik_inv_st` is Interkassa's success, exactly as it spells it.
bool isSuccess(const std::string& state) noexcept
{
  return state == billing_api::toStringStd(billing_api::InterkassaInvoiceState::Success);
}

std::optional<BillingFailure> notify(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  const bool approved                                    = row.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const std::optional<billing_api::CentsOrZero> credited = payments::centsOrZero(row.amount().value());
  const boxpp::CreateResult<FundsOrZero> delta           = approved && credited ? FundsOrZeroValidator::create(FundsOrZero::Fields{
                                                                                    .money_type_id = row.money_type_id(),
                                                                                    .currency_id   = row.currency_id(),
                                                                                    .amount        = *credited,
                                                                        })
                                                                                : boxpp::CreateResult<FundsOrZero>{};
  // The approval's notice names InterKassa by hand today (DepositAPI.cpp:1280): the same provider.
  const boxpp::CreateResult<BalanceUpdated> event = BalanceUpdatedValidator::create(BalanceUpdated::Fields{
    .player_id        = row.player_id(),
    .reason           = approved ? billing_api::UpdateBalanceReason::DepositApproveByPp : billing_api::UpdateBalanceReason::DepositDeclineByPp,
    .transaction_uuid = row.uuid(),
    .psp_id           = billing_api::PspId::InterKassa,
    .delta            = delta.model ? std::optional<FundsOrZero>(*delta.model) : std::nullopt,
    .bonuses_updated  = approved,
  });
  if (!event.model)
  {
    return internal("BalanceUpdated: " + event.error.value_or(""));
  }
  return events::balanceUpdated(tx, settings, *event.model);
}

/// Today's depositCurrencyConversionFail on the webhook (InterkassaP2PPp.cpp:293-334): a
/// DepositCurrencyConversionFailed row for the paid amount (no balance effect), the error text as the answer.
Settled conversionFailed(BillingTx& tx,
                         Billing& billing,
                         const PaymentTransactionData& latest,
                         billing_api::Currency currency,
                         std::int64_t paidCents,
                         const std::optional<std::string>& providerId,
                         const std::string& errorText) noexcept
{
  const std::optional<billing_api::Cents> amount     = payments::cents(paidCents);
  const std::optional<billing_api::CentsOrZero> zero = payments::centsOrZero(0);
  if (!amount || !zero)
  {
    return Settled::fail(internal("an Interkassa amount is out of range"));
  }
  const Outcome<NewPaymentTransactionData> row = payments::newRow(NewPaymentTransactionData::Fields{
    .uuid                            = latest.uuid(),
    .player_id                       = latest.player_id(),
    .type_id                         = billing_api::TransactionType::DepositCurrencyConversionFailed,
    .money_type_id                   = billing_api::MoneyType::RealMoney,
    .currency_id                     = currency,
    .amount                          = *amount,
    .fee                             = *zero,
    .country_tax                     = *zero,
    .resolution_id                   = std::nullopt,
    .psp_id                          = billing_api::PspId::InterKassa,
    .player_payment_method_id        = std::nullopt,
    .payment_provider_transaction_id = payments::pspTxId(providerId.value_or("")),
    .request_to_payment_provider     = std::nullopt,
    .payment_provider_response       = payments::payload(errorText),
    .commentary                      = std::nullopt,
  });
  if (!row.ok())
  {
    return Settled::fail(*row.failure);
  }
  const Outcome<PaymentTransactionData> recorded = payments::record(tx, billing.settings(), *row.value);
  if (!recorded.ok())
  {
    return Settled::fail(*recorded.failure);
  }
  return Settled::of(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText));
}

Settled settle(BillingTx& tx,
               Billing& billing,
               const InterkassaSettings& settings,
               const InterkassaDepositNotification& notification,
               const std::map<std::string, std::string>& fields,
               const boxpp::Uuid& uuid) noexcept
{
  // TODO(billing): no filter on the provider or the payment's kind: the webhook acts on any payment with
  // this uuid; kept. Today: InterkassaP2PPp.cpp:244-258.
  const Outcome<std::optional<PaymentTransactionData>> latestRead = storage::latestRowLocked(tx, uuid);
  if (!latestRead.ok())
  {
    return Settled::fail(*latestRead.failure);
  }
  // Today's codes here are Interkassa's own (FailedToFindTransactionId = 2, 0, FailedCheckoutCheck = 3,
  // InterkassaP2PPp.cpp:34-39), which the handler dropped: the texts are the answer.
  if (!*latestRead.value)
  {
    return Settled::fail(badRequest("failed to find transaction by uuid: " + notification.ik_pm_no()));
  }
  const PaymentTransactionData& latest = **latestRead.value;
  // TODO(billing): the only duplicate guard is "the latest row isn't approved": a success after a decline
  // credits, and a repeated success answers 400 (bug B10); kept (the lock above is the one change: two
  // concurrent successes no longer both credit).
  if (latest.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return Settled::fail(badRequest("transaction is already finished"));
  }
  const std::optional<InterkassaCheckout> checkout = checkoutFor(settings, "ua");
  if (!checkout)
  {
    return Settled::fail(internal("no such 'ua' geo found in Interkassa settings"));
  }
  if (notification.ik_co_id() != checkout->id())
  {
    return Settled::fail(badRequest("checkoutId is different: " + notification.ik_co_id()));
  }

  // TODO(billing): truncates ("10.29" → 1028, bug B11); kept. Today a text that isn't a number threw
  // boost::bad_lexical_cast, a 500; Internal here.
  const std::optional<std::int64_t> paid = money::centsTruncated(notification.ik_am());
  if (!paid)
  {
    return Settled::fail(internal("bad lexical cast: ik_am " + notification.ik_am()));
  }
  const std::optional<billing_api::Currency> currency = currencyOf(notification.ik_cur());
  if (!currency)
  {
    // TODO(billing): today an unknown currency read as Invalid and its conversion failed with this row; the
    // row can't hold an invalid currency, so it is recorded in the payment's currency.
    return conversionFailed(
      tx, billing, latest, latest.currency_id(), *paid, notification.ik_trn_id(), "to base currency funds: unknown currency " + notification.ik_cur());
  }
  // TODO(billing): the exchange rate may be fetched while the payment's row is locked (UAH's fixed rate needs
  // no call).
  const Outcome<std::int64_t> paidBase = billing.exchange().toBase(*paid, *currency);
  if (!paidBase.ok())
  {
    return conversionFailed(tx, billing, latest, *currency, *paid, notification.ik_trn_id(), "to base currency funds: " + paidBase.failure->description());
  }
  // What was paid, at today's rate, less the latest row's fee (the link row's, or a later decline's copy of
  // it): the ceil overshoot of the form's amount is credited too (nuance 7).
  const std::int64_t delta = *paidBase.value - latest.fee().value();
  // TODO(billing): every state but success is recorded and notified as a decline, intermediate ones
  // (process, waitAccept) too, and a later success still credits (bug B9); kept.
  const bool approved = isSuccess(notification.ik_inv_st());
  // TODO(billing): a payment smaller than the fee gives a negative credit, which today's balance code refused
  // with a logic_error: a 500 on every retry; kept as Internal. Today: BalanceController.cpp:1037-1040.
  if (approved && delta < 0)
  {
    return Settled::fail(internal("negative deposit delta: " + std::to_string(delta)));
  }
  const std::optional<billing_api::Cents> amount     = payments::cents(delta);
  const std::optional<billing_api::CentsOrZero> zero = payments::centsOrZero(0);
  if (!amount || !zero)
  {
    return Settled::fail(internal("an Interkassa amount is out of range"));
  }
  const Outcome<NewPaymentTransactionData> row = payments::newRow(NewPaymentTransactionData::Fields{
    .uuid      = latest.uuid(),
    .player_id = latest.player_id(),
    .type_id =
      approved ? billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider : billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider,
    .money_type_id                   = billing_api::MoneyType::RealMoney,
    .currency_id                     = billing.exchange().baseCurrency(),
    .amount                          = *amount,
    .fee                             = latest.fee(),
    .country_tax                     = *zero,
    .resolution_id                   = std::nullopt,
    .psp_id                          = billing_api::PspId::InterKassa,
    .player_payment_method_id        = std::nullopt,
    .payment_provider_transaction_id = payments::pspTxId(notification.ik_trn_id().value_or("")),
    .request_to_payment_provider     = std::nullopt,
    .payment_provider_response       = payments::payload(webhookJson(fields)),
    .commentary                      = std::nullopt,
  });
  if (!row.ok())
  {
    return Settled::fail(*row.failure);
  }
  const Outcome<PaymentTransactionData> recorded = approved ? payments::record(tx,
                                                                               billing.settings(),
                                                                               *row.value,
                                                                               [](const PaymentTransactionData& stored)
                                                                               {
                                                                                 return ledger::depositApproved(stored, stored.amount().value());
                                                                               })
                                                            : payments::record(tx, billing.settings(), *row.value);
  if (!recorded.ok())
  {
    return Settled::fail(*recorded.failure);
  }
  if (const std::optional<BillingFailure> notified = notify(tx, billing.settings(), *recorded.value))
  {
    return Settled::fail(*notified);
  }
  return Settled::of(std::nullopt);
}

} // namespace

std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept
{
  const std::optional<InterkassaSettings>& configured = billing.settings().providers().interkassa();
  if (!configured)
  {
    return internal("InterKassa is not configured");
  }
  const InterkassaSettings& settings              = *configured;
  const std::map<std::string, std::string> fields = decodedBodyForm(request.body());
  // TODO(billing): review — changed from today: in test builds (__ALLOW_BOTS__) a webhook with is_test=true was
  // checked with the key "DummySecretKey" and the checkout "DummyCheckoutId" (InterkassaP2PPp.cpp:230-237,
  // 279), so anyone could approve a deposit there; here the configured ones always (HANDOVER S5).
  if (!interkassaWebhookSigned(fields, settings.secret_key()))
  {
    return badRequest("failed signature check");
  }
  // TODO(billing): today a missing field read as "" and failed later (a missing ik_am was a 500); here a
  // webhook without one of the required fields answers 400 before the payment is read.
  const boxpp::CreateResult<InterkassaDepositNotification> notification =
    formModel<InterkassaDepositNotification, InterkassaDepositNotificationValidator>(fields);
  if (!notification.model)
  {
    return badRequest("Interkassa webhook: " + notification.error.value_or(""));
  }
  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(notification.model->ik_pm_no()).value;
  if (!uuid)
  {
    return badRequest("failed to find transaction by uuid: " + notification.model->ik_pm_no());
  }
  const Settled settled = billing.storage().write<std::optional<BillingFailure>>(
    [&billing, &settings, &notification, &fields, &uuid](BillingTx& tx)
    {
      return settle(tx, billing, settings, *notification.model, fields, *uuid);
    });
  if (!settled.ok())
  {
    return *settled.failure;
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), *uuid);
  return *settled.value;
}

} // namespace billing::providers::interkassa
