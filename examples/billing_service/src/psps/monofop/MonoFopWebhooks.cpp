#include "psps/monofop/MonoFopWebhooks.hpp"

#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/psps/MonoFopInvoiceWebhookValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"
#include "psps/monofop/MonoFopRows.hpp"
#include "psps/monofop/MonoFopStatusMap.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>
#include <string>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::monofop
{

namespace
{

// The payment method an approved deposit is paid with: today's savePaymentMethod(db, "") on
// (player, MonoFop, data ""), MonoFopPp.cpp:211-241. Other rows have none.
boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>>
getPaymentMethodOf(BillingTx& tx, const PaymentTransactionData& previous, bool approved) noexcept
{
  if (!approved)
  {
    return boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>>::of(std::nullopt);
  }

  // TODO(billing): today a failure to save the method is swallowed and the row is written without one
  // (MonoFopPp.cpp:233-238); here it fails the webhook.
  const boxpp::StorageResult<PlayerPaymentMethodData> saved = tx.savePaymentMethodByData(expectValid(NewPlayerPaymentMethodDataValidator::create({
                                                                                                       .player_id       = previous.player_id(),
                                                                                                       .psp_id          = billing_api::PspId::MonoFop,
                                                                                                       .data            = payments::getPayload(""),
                                                                                                       .payment_account = std::nullopt,
                                                                                                     }),
                                                                                                     "NewPlayerPaymentMethodData"));

  if (!saved.ok())
  {
    return boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>>::ofError(boxpp::errorOf(saved));
  }

  return boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>>::of(saved.value->id());
}

// What the player's apps are told (today's notifyBalanceUpdated in the handler, DepositAPI.cpp:1338-1362):
// an approval with the credited amount and the bonuses, a decline without; the other statuses nothing.
std::optional<boxpp::ServiceError> notifyPlayer(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  if (row.type_id() == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider)
  {
    return events::balanceUpdated(tx,
                                  settings,
                                  expectValid(BalanceUpdatedValidator::create({
                                                .player_id        = row.player_id(),
                                                .reason           = billing_api::UpdateBalanceReason::DepositDeclineByPp,
                                                .transaction_uuid = row.uuid(),
                                                .psp_id           = billing_api::PspId::MonoFop,
                                                .bonuses_updated  = false,
                                              }),
                                              "BalanceUpdated"));
  }

  if (row.type_id() != billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
  {
    return std::nullopt;
  }

  const std::optional<billing_api::CentsOrZero> credited = payments::getCentsOrZero(row.amount().value());
  if (!credited)
  {
    return internal("MonoFop: an approved amount is negative: " + std::to_string(row.amount().value()));
  }

  const FundsOrZero delta = expectValid(FundsOrZeroValidator::create({
                                          .money_type_id = row.money_type_id(),
                                          .currency_id   = row.currency_id(),
                                          .amount        = *credited,
                                        }),
                                        "FundsOrZero");

  return events::balanceUpdated(tx,
                                settings,
                                expectValid(BalanceUpdatedValidator::create({
                                              .player_id        = row.player_id(),
                                              .reason           = billing_api::UpdateBalanceReason::DepositApproveByPp,
                                              .transaction_uuid = row.uuid(),
                                              .psp_id           = billing_api::PspId::MonoFop,
                                              .delta            = delta,
                                              .bonuses_updated  = true,
                                            }),
                                            "BalanceUpdated"));
}

// The webhook's one transaction: the payment locked, today's checks, the status's row (or the conversion
// failure's). The value is the conversion error when that row was written (the webhook then answers 500,
// as today), std::nullopt when the status's row was.
boxpp::ServiceResult<std::optional<std::string>> appendStatus(BillingService& billing,
                                                              BillingTx& tx,
                                                              const boxpp::Uuid& transactionUuid,
                                                              std::int64_t requestedCents,
                                                              const std::optional<billing_api::TransactionType>& newType,
                                                              const MonoFopInvoiceWebhook& webhook,
                                                              const std::string& body) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(transactionUuid);
  if (!latestRowLocked.ok())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(boxpp::errorOf(latestRowLocked));
  }

  if (!*latestRowLocked.value)
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(badRequest("No transaction found by uuid: " + transactionUuid.value()));
  }

  const PaymentTransactionData& previous = **latestRowLocked.value;
  // Webhooks may come out of order: the strict table refuses any step it doesn't expect.
  if (!isTrueDepositStatusOrder(previous.type_id(), newType))
  {
    // TODO(billing): the text always names DepositWebhookApprovedByPaymentProvider, whatever the status
    // (bug #5); kept. Today: MonoFopPp.cpp:116-121.
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(badRequest("incorrect transaction order from " +
                                                                                billing_api::toStringStd(previous.type_id()) +
                                                                                " to DepositWebhookApprovedByPaymentProvider: " + transactionUuid.value()));
  }

  // Monobank reports what was paid in UAH whatever the invoice's currency, and its rate isn't ours: the player
  // is credited the amount they requested (today's comment, MonoFopPp.cpp:124-130), in the latest row's money.
  // TODO(billing): Monobank's amount is never compared with it (bug #6): a partial payment credits in full; kept.
  const boxpp::ServiceResult<std::int64_t> converted = billing.getExchange().toBase(requestedCents, previous.currency_id());
  if (!converted.ok())
  {
    const std::string errorText = "to base currency funds: " + converted.error->message();

    const boxpp::ServiceResult<PaymentTransactionData> recorded = recordConversionFailure(
      tx, billing.getSettings(), previous, previous.money_type_id(), previous.currency_id(), requestedCents, std::optional<std::string>(body), errorText);

    if (!recorded.ok())
    {
      return boxpp::ServiceResult<std::optional<std::string>>::ofError(*recorded.error);
    }

    return boxpp::ServiceResult<std::optional<std::string>>::of(errorText);
  }

  if (!newType)
  {
    // TODO(billing): an unknown status passes the order check, then today's updateBalance throws on its
    // Invalid reason: 500 and Monobank retries forever (bug #4); kept (here 503, nothing written).
    // Today: MonoFopPp.cpp:721-725, BalanceController.cpp:604-607.
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(
      internal("unknown MonoFop invoice status '" + webhook.status().value_or("") + "' for " + transactionUuid.value()));
  }

  const bool approved                            = newType == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const std::optional<billing_api::Cents> amount = payments::getCents(*converted.value);
  const boxpp::ServiceResult<std::optional<billing_api::PlayerPaymentMethodId>> paymentMethodOf = getPaymentMethodOf(tx, previous, approved);
  if (!amount)
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(
      internal("MonoFop: a converted amount breaks its type: " + std::to_string(*converted.value)));
  }

  if (!paymentMethodOf.ok())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(*paymentMethodOf.error);
  }

  // The row being built: the latest row's fields (its fee included, as today) with what the webhook says.
  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(previous, *newType);
  fields.currency_id                       = billing.getExchange().getBaseCurrency();
  fields.amount                            = *amount;
  fields.player_payment_method_id          = *paymentMethodOf.value;
  // TODO(billing): today an absent invoiceId is stored as ""; here no provider id.
  fields.psp_transaction_id = payments::getPspTxId(webhook.invoiceId().value_or(""));
  // Today the body re-serialised from its parsed JSON (MonoFopPp.cpp:196, 255); here as received.
  fields.psp_response                                        = payments::getPayload(body);
  const boxpp::ServiceResult<NewPaymentTransactionData> next = payments::getNewRow(fields);
  if (!next.ok())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(*next.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> recorded = approved ? payments::record(tx,
                                                                                            billing.getSettings(),
                                                                                            *next.value,
                                                                                            [](const PaymentTransactionData& row)
                                                                                            {
                                                                                              return ledger::depositApproved(row, row.amount().value());
                                                                                            })
                                                                         : payments::record(tx, billing.getSettings(), *next.value);

  if (!recorded.ok())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(*recorded.error);
  }

  if (const std::optional<boxpp::ServiceError> notified = notifyPlayer(tx, billing.getSettings(), *recorded.value))
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(*notified);
  }

  return boxpp::ServiceResult<std::optional<std::string>>::of(std::nullopt);
}

} // namespace

boxpp::ServiceResult<MonoFopInvoiceWebhook> getInvoice(const std::string& body) noexcept
{
  if (nlohmann::json::parse(body, nullptr, false).is_discarded())
  {
    return boxpp::ServiceResult<MonoFopInvoiceWebhook>::ofError(badRequest("the body is not JSON"));
  }

  const boxpp::CreateResult<MonoFopInvoiceWebhook> modelOfJson = getModelOfJson<MonoFopInvoiceWebhook, MonoFopInvoiceWebhookValidator>(body);
  if (!modelOfJson.model)
  {
    // Today a JSON body that isn't an object, or a field that isn't a string, threw: 500.
    return boxpp::ServiceResult<MonoFopInvoiceWebhook>::ofError(internal("MonoFop webhook: " + modelOfJson.error.value_or("not an invoice")));
  }

  return boxpp::ServiceResult<MonoFopInvoiceWebhook>::of(*modelOfJson.model);
}

std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing,
                                                         const boxpp::Uuid& transactionUuid,
                                                         std::int64_t requestedCents,
                                                         const MonoFopInvoiceWebhook& invoice,
                                                         const std::string& body) noexcept
{
  const std::optional<billing_api::TransactionType> transactionType = getTransactionType(invoice.status().value_or(""));

  const boxpp::ServiceResult<std::optional<std::string>> written = billing.getStorage().write<std::optional<std::string>>(
    [&](BillingTx& tx)
    {
      return appendStatus(billing, tx, transactionUuid, requestedCents, transactionType, invoice, body);
    });

  if (!written.ok())
  {
    return *written.error;
  }

  if (written.value && *written.value)
  {
    return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, **written.value);
  }

  return std::nullopt;
}

} // namespace billing::psps::monofop
