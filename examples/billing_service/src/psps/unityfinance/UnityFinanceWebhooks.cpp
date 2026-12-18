#include "psps/unityfinance/UnityFinanceWebhooks.hpp"

#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/psps/UnityFinanceDepositNotificationValidator.hpp"
#include "generated/cpp/models/psps/UnityFinanceSettings.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Amounts.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/transport/FormModel.hpp"
#include "psps/unityfinance/UnityFinanceStatuses.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>
#include <map>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::unityfinance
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

/// The currency UnityFinance spells `text` (ISO letters, exactly), std::nullopt for anything else.
std::optional<billing_api::Currency> getCurrency(const std::string& text) noexcept
{
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(text);
  return currency && billing_api::toStringStd(*currency) == text ? currency : std::nullopt;
}

std::optional<boxpp::ServiceError> notify(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  const bool approved = row.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const bool declined = row.type_id() == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
  // The queued, disputed, awaiting and expired rows notify nobody (DepositAPI.cpp:1504-1539).
  if (!approved && !declined)
  {
    return std::nullopt;
  }

  const std::optional<billing_api::CentsOrZero> credited = payments::getCentsOrZero(row.amount().value());

  const boxpp::CreateResult<FundsOrZero> delta = approved && credited ? FundsOrZeroValidator::create({
                                                                          .money_type_id = row.money_type_id(),
                                                                          .currency_id   = row.currency_id(),
                                                                          .amount        = *credited,
                                                                        })
                                                                      : boxpp::CreateResult<FundsOrZero>{};

  const boxpp::CreateResult<BalanceUpdated> event = BalanceUpdatedValidator::create({
    .player_id        = row.player_id(),
    .reason           = approved ? billing_api::UpdateBalanceReason::DepositApproveByPp : billing_api::UpdateBalanceReason::DepositDeclineByPp,
    .transaction_uuid = row.uuid(),
    .psp_id           = row.psp_id(),
    .delta            = delta.model ? std::optional<FundsOrZero>(*delta.model) : std::nullopt,
    .bonuses_updated  = approved,
  });

  if (!event.model)
  {
    return internal("BalanceUpdated: " + event.error.value_or(""));
  }

  return events::balanceUpdated(tx, settings, *event.model);
}

/// Today's depositCurrencyConversionFail on the webhook (UnityFinancePp.cpp:291-324): a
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
    return Settled::ofError(internal("a UnityFinance amount is out of range"));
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
    .psp_id                   = billing_api::PspId::UnityFinance,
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
               const UnityFinanceSettings& settings,
               const UnityFinanceDepositNotification& notification,
               const std::map<std::string, std::string>& fields,
               const boxpp::Uuid& uuid) noexcept
{
  // TODO(billing): no filter on the provider or the payment's kind: the webhook acts on any payment with
  // this uuid; kept. Today: UnityFinancePp.cpp:235-256.
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(uuid);
  if (!latestRowLocked.ok())
  {
    return Settled::ofError(boxpp::errorOf(latestRowLocked));
  }

  if (!*latestRowLocked.value)
  {
    return Settled::ofError(badRequest(billing_api::DepositErrorCode::DepositNoTransactionUuid, "No transaction found by uuid: " + notification.ik_pm_no()));
  }

  const PaymentTransactionData& latest = **latestRowLocked.value;
  // TODO(billing): the only duplicate guard is "the latest row isn't approved": a success after canceled or
  // expired credits, and a repeated success answers 400, which UnityFinance may retry (bugs 4, nuance 14);
  // kept (the lock above is the one change: two concurrent successes no longer both credit).
  if (latest.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return Settled::ofError(badRequest(billing_api::DepositErrorCode::DepositAlreadyFinished, "transaction is already finished"));
  }

  // The amount and fee recorded at link generation (today's two sub-selects `a` and `b`). TODO(billing):
  // without a link row (its generation failed) both read as 0 today, and a success then credits 0; kept.
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> linkRead =
    tx.getLatestRowOfType(uuid, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider);

  if (!linkRead.ok())
  {
    return Settled::ofError(boxpp::errorOf(linkRead));
  }

  const std::optional<PaymentTransactionData>& link = *linkRead.value;
  if (!link && latest.type_id() == billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider)
  {
    return Settled::ofError(internal(billing_api::DepositErrorCode::DepositInsufficientData, "No initial amount found"));
  }

  // TODO(billing): the checkout id is checked after the payment is read (bug 10); kept.
  if (notification.ik_co_id() != settings.checkout_id())
  {
    return Settled::ofError(badRequest(billing_api::DepositErrorCode::DepositDataMismatch, "checkoutId is different: " + notification.ik_co_id()));
  }

  const boxpp::ServiceResult<billing_api::TransactionType> depositRowTypeOf = getDepositRowTypeOf(notification.ik_inv_st());
  if (!depositRowTypeOf.ok())
  {
    return Settled::ofError(*depositRowTypeOf.error);
  }

  // TODO(billing): truncates ("10.29" → 1028, bug 3); kept. Today a text that isn't a number threw
  // boost::bad_lexical_cast, a 500; Internal here.
  const std::optional<std::int64_t> paid = money::getCentsTruncated(notification.ik_am());
  if (!paid)
  {
    return Settled::ofError(internal("bad lexical cast: ik_am " + notification.ik_am()));
  }

  // TODO(billing): ik_cur and ik_am are not compared with the invoice (nuance 13); kept.
  const std::optional<billing_api::Currency> currency = getCurrency(notification.ik_cur());
  if (!currency)
  {
    // TODO(billing): today an unknown currency read as Invalid and its conversion failed with this row; the
    // row can't hold an invalid currency, so it is recorded in the payment's currency.
    return conversionFailed(
      tx, billing, latest, latest.currency_id(), *paid, notification.ik_trn_id(), "to base currency funds: unknown currency " + notification.ik_cur());
  }

  // TODO(billing): the exchange rate may be fetched while the payment's row is locked.
  const boxpp::ServiceResult<std::int64_t> paidBase = billing.getExchange().toBase(*paid, *currency);
  if (!paidBase.ok())
  {
    return conversionFailed(tx, billing, latest, *currency, *paid, notification.ik_trn_id(), "to base currency funds: " + paidBase.error->message());
  }

  const std::int64_t requestedCents = link ? link->amount().value() : 0;
  const std::int64_t linkFeeCents   = link ? link->fee().value() : 0;
  // TODO(billing): the fee is subtracted twice on the rows that aren't approved: the latest row's, then the
  // link row's (bug 1); kept. Today: UnityFinancePp.cpp:403-412.
  const std::int64_t paidAfterFees = *paidBase.value - latest.fee().value() - linkFeeCents;
  const bool approved              = *depositRowTypeOf.value == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  // TODO(billing): an approval credits the amount requested at link generation, whatever was paid
  // (under- and over-payments, bug 2); kept. Today: UnityFinancePp.cpp:414.
  const std::optional<billing_api::Cents> amount     = payments::getCents(approved ? requestedCents : paidAfterFees);
  const std::optional<billing_api::CentsOrZero> fee  = payments::getCentsOrZero(linkFeeCents);
  const std::optional<billing_api::CentsOrZero> zero = payments::getCentsOrZero(0);
  if (!amount || !fee || !zero)
  {
    return Settled::ofError(internal("a UnityFinance amount is out of range"));
  }

  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(NewPaymentTransactionData::Fields{
    .uuid                     = latest.uuid(),
    .player_id                = latest.player_id(),
    .type_id                  = *depositRowTypeOf.value,
    .money_type_id            = approved ? latest.money_type_id() : billing_api::MoneyType::RealMoney,
    .currency_id              = approved ? latest.currency_id() : billing.getExchange().getBaseCurrency(),
    .amount                   = *amount,
    .fee                      = *fee,
    .country_tax              = *zero,
    .resolution_id            = std::nullopt,
    .psp_id                   = billing_api::PspId::UnityFinance,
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

boxpp::ServiceResult<UnityFinanceDepositNotification> getNotification(const std::map<std::string, std::string>& fields) noexcept
{
  // TODO(billing): today a missing field read as "" and failed later (a missing ik_am was a 500); here a
  // webhook without one of the required fields answers 400 before the payment is read.
  const boxpp::CreateResult<UnityFinanceDepositNotification> notification =
    getFormModel<UnityFinanceDepositNotification, UnityFinanceDepositNotificationValidator>(fields);

  if (!notification.model)
  {
    return boxpp::ServiceResult<UnityFinanceDepositNotification>::ofError(badRequest("UnityFinance webhook: " + notification.error.value_or("")));
  }

  return boxpp::ServiceResult<UnityFinanceDepositNotification>::of(*notification.model);
}

std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing,
                                                         const UnityFinanceSettings& settings,
                                                         const UnityFinanceDepositNotification& notification,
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

} // namespace billing::psps::unityfinance
