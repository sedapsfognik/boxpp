#include "psps/interkassa/InterkassaWebhooks.hpp"

#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/InterkassaInvoiceState.hpp"
#include "generated/cpp/enums/InterkassaInvoiceStateConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/psps/InterkassaSettings.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Amounts.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/interkassa/InterkassaCheckouts.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>
#include <map>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::interkassa
{

namespace
{

/// What the webhook's transaction did, once committed: std::nullopt, answered 200; or a boxpp::ServiceError to answer
/// although its row was recorded (a failed conversion, as today).
using Settled = boxpp::ServiceResult<std::optional<boxpp::ServiceError>>;

/// The decoded form as today's handler held it (a JSON object of strings, keys in order), for the rows'
/// response column. TODO(billing): today's dump() throws on text that isn't UTF-8 (a 500); here it is replaced.
std::string getWebhookJson(const std::map<std::string, std::string>& fields) noexcept
{
  const nlohmann::json object(fields);
  return object.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// The currency Interkassa spells `text` (ISO letters, exactly), std::nullopt for anything else.
std::optional<billing_api::Currency> getCurrency(const std::string& text) noexcept
{
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(text);
  return currency && billing_api::toStringStd(*currency) == text ? currency : std::nullopt;
}

/// Whether `ik_inv_st` is Interkassa's success, exactly as it spells it.
bool isSuccess(const std::string& state) noexcept
{
  return state == billing_api::toStringStd(billing_api::InterkassaInvoiceState::Success);
}

std::optional<boxpp::ServiceError> notify(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  const bool approved                                    = row.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const std::optional<billing_api::CentsOrZero> credited = payments::getCentsOrZero(row.amount().value());

  const boxpp::CreateResult<FundsOrZero> delta = approved && credited ? FundsOrZeroValidator::create({
                                                                          .money_type_id = row.money_type_id(),
                                                                          .currency_id   = row.currency_id(),
                                                                          .amount        = *credited,
                                                                        })
                                                                      : boxpp::CreateResult<FundsOrZero>{};

  // The approval's notice names InterKassa by hand today (DepositAPI.cpp:1280): the same provider.
  const boxpp::CreateResult<BalanceUpdated> event = BalanceUpdatedValidator::create({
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
                         BillingService& billing,
                         const PaymentTransactionData& latest,
                         billing_api::Currency currency,
                         std::int64_t paidCents,
                         const std::optional<std::string>& pspId,
                         const std::string& errorText) noexcept
{
  const std::optional<billing_api::Cents> amount     = payments::getCents(paidCents);
  const std::optional<billing_api::CentsOrZero> zero = payments::getCentsOrZero(0);
  if (!amount || !zero)
  {
    return Settled::ofError(internal("an Interkassa amount is out of range"));
  }

  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(NewPaymentTransactionData::Fields{
    .uuid                     = latest.uuid(),
    .player_id                = latest.player_id(),
    .type_id                  = billing_api::TransactionType::DepositCurrencyConversionFailed,
    .money_type_id            = billing_api::MoneyType::RealMoney,
    .currency_id              = currency,
    .amount                   = *amount,
    .fee                      = *zero,
    .country_tax              = *zero,
    .resolution_id            = std::nullopt,
    .psp_id                   = billing_api::PspId::InterKassa,
    .player_payment_method_id = std::nullopt,
    .psp_transaction_id       = payments::getPspTxId(pspId.value_or("")),
    .request_to_psp           = std::nullopt,
    .psp_response             = payments::getPayload(errorText),
    .commentary               = std::nullopt,
  });

  if (!row.ok())
  {
    return Settled::ofError(*row.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> recorded = payments::record(tx, billing.getSettings(), *row.value);
  if (!recorded.ok())
  {
    return Settled::ofError(*recorded.error);
  }

  return Settled::of(internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, errorText));
}

Settled settle(BillingTx& tx,
               BillingService& billing,
               const InterkassaSettings& settings,
               const InterkassaDepositNotification& notification,
               const std::map<std::string, std::string>& fields,
               const boxpp::Uuid& uuid) noexcept
{
  // TODO(billing): no filter on the provider or the payment's kind: the webhook acts on any payment with
  // this uuid; kept. Today: InterkassaP2PPp.cpp:244-258.
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(uuid);
  if (!latestRowLocked.ok())
  {
    return Settled::ofError(boxpp::errorOf(latestRowLocked));
  }

  // Today's codes here are Interkassa's own (FailedToFindTransactionId = 2, 0, FailedCheckoutCheck = 3,
  // InterkassaP2PPp.cpp:34-39), which the handler dropped: the texts are the answer.
  if (!*latestRowLocked.value)
  {
    return Settled::ofError(badRequest("failed to find transaction by uuid: " + notification.ik_pm_no()));
  }

  const PaymentTransactionData& latest = **latestRowLocked.value;
  // TODO(billing): the only duplicate guard is "the latest row isn't approved": a success after a decline
  // credits, and a repeated success answers 400 (bug B10); kept (the lock above is the one change: two
  // concurrent successes no longer both credit).
  if (latest.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return Settled::ofError(badRequest("transaction is already finished"));
  }

  const std::optional<InterkassaCheckout> checkoutFor = getCheckoutFor(settings, "ua");
  if (!checkoutFor)
  {
    return Settled::ofError(internal("no such 'ua' geo found in Interkassa settings"));
  }

  if (notification.ik_co_id() != checkoutFor->id())
  {
    return Settled::ofError(badRequest("checkoutId is different: " + notification.ik_co_id()));
  }

  // TODO(billing): truncates ("10.29" → 1028, bug B11); kept. Today a text that isn't a number threw
  // boost::bad_lexical_cast, a 500; Internal here.
  const std::optional<std::int64_t> paid = money::getCentsTruncated(notification.ik_am());
  if (!paid)
  {
    return Settled::ofError(internal("bad lexical cast: ik_am " + notification.ik_am()));
  }

  const std::optional<billing_api::Currency> currency = getCurrency(notification.ik_cur());
  if (!currency)
  {
    // TODO(billing): today an unknown currency read as Invalid and its conversion failed with this row; the
    // row can't hold an invalid currency, so it is recorded in the payment's currency.
    return conversionFailed(
      tx, billing, latest, latest.currency_id(), *paid, notification.ik_trn_id(), "to base currency funds: unknown currency " + notification.ik_cur());
  }

  // TODO(billing): the exchange rate may be fetched while the payment's row is locked (UAH's fixed rate needs
  // no call).
  const boxpp::ServiceResult<std::int64_t> paidBase = billing.getExchange().toBase(*paid, *currency);
  if (!paidBase.ok())
  {
    return conversionFailed(tx, billing, latest, *currency, *paid, notification.ik_trn_id(), "to base currency funds: " + paidBase.error->message());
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
    return Settled::ofError(internal("negative deposit delta: " + std::to_string(delta)));
  }

  const std::optional<billing_api::Cents> amount     = payments::getCents(delta);
  const std::optional<billing_api::CentsOrZero> zero = payments::getCentsOrZero(0);
  if (!amount || !zero)
  {
    return Settled::ofError(internal("an Interkassa amount is out of range"));
  }

  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(NewPaymentTransactionData::Fields{
    .uuid      = latest.uuid(),
    .player_id = latest.player_id(),
    .type_id =
      approved ? billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider : billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider,
    .money_type_id            = billing_api::MoneyType::RealMoney,
    .currency_id              = billing.getExchange().getBaseCurrency(),
    .amount                   = *amount,
    .fee                      = latest.fee(),
    .country_tax              = *zero,
    .resolution_id            = std::nullopt,
    .psp_id                   = billing_api::PspId::InterKassa,
    .player_payment_method_id = std::nullopt,
    .psp_transaction_id       = payments::getPspTxId(notification.ik_trn_id().value_or("")),
    .request_to_psp           = std::nullopt,
    .psp_response             = payments::getPayload(getWebhookJson(fields)),
    .commentary               = std::nullopt,
  });

  if (!row.ok())
  {
    return Settled::ofError(*row.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> recorded = approved ? payments::record(tx,
                                                                                            billing.getSettings(),
                                                                                            *row.value,
                                                                                            [](const PaymentTransactionData& stored)
                                                                                            {
                                                                                              return ledger::depositApproved(stored, stored.amount().value());
                                                                                            })
                                                                         : payments::record(tx, billing.getSettings(), *row.value);

  if (!recorded.ok())
  {
    return Settled::ofError(*recorded.error);
  }

  if (const std::optional<boxpp::ServiceError> notified = notify(tx, billing.getSettings(), *recorded.value))
  {
    return Settled::ofError(*notified);
  }

  return Settled::of(std::nullopt);
}

} // namespace

std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing,
                                                         const InterkassaSettings& settings,
                                                         const InterkassaDepositNotification& notification,
                                                         const std::map<std::string, std::string>& fields,
                                                         const boxpp::Uuid& uuid) noexcept
{
  const Settled settled = billing.getStorage().write<std::optional<boxpp::ServiceError>>(
    [&billing, &settings, &notification, &fields, &uuid](BillingTx& tx)
    {
      return settle(tx, billing, settings, notification, fields, uuid);
    });

  if (!settled.ok())
  {
    return *settled.error;
  }

  return *settled.value;
}

} // namespace billing::psps::interkassa
