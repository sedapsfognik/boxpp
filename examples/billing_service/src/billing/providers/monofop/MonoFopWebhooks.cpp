#include "billing/providers/monofop/MonoFopWebhooks.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/events/Events.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/monofop/MonoFopDestination.hpp"
#include "billing/providers/monofop/MonoFopRows.hpp"
#include "billing/providers/monofop/MonoFopSignature.hpp"
#include "billing/providers/monofop/MonoFopStatusMap.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/providers/MonoFopInvoiceWebhookValidator.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodDataValidator.hpp"

#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

namespace billing::providers::monofop
{

namespace
{

// The payment method an approved deposit is paid with: today's savePaymentMethod(db, "") on
// (player, MonoFop, data ""), MonoFopPp.cpp:211-241. Other rows have none.
Outcome<std::optional<billing_api::PlayerPaymentMethodId>> paymentMethodOf(BillingTx& tx, const PaymentTransactionData& previous, bool approved) noexcept
{
  if (!approved)
  {
    return Outcome<std::optional<billing_api::PlayerPaymentMethodId>>::of(std::nullopt);
  }
  // TODO(billing): today a failure to save the method is swallowed and the row is written without one
  // (MonoFopPp.cpp:233-238); here it fails the webhook.
  const Outcome<PlayerPaymentMethodData> saved =
    storage::savePaymentMethodByData(tx,
                                     expectValid(NewPlayerPaymentMethodDataValidator::create(NewPlayerPaymentMethodData::Fields{
                                                   .player_id       = previous.player_id(),
                                                   .psp_id          = billing_api::PspId::MonoFop,
                                                   .data            = payments::payload(""),
                                                   .payment_account = std::nullopt,
                                                 }),
                                                 "NewPlayerPaymentMethodData"));
  if (!saved.ok())
  {
    return Outcome<std::optional<billing_api::PlayerPaymentMethodId>>::fail(*saved.failure);
  }
  return Outcome<std::optional<billing_api::PlayerPaymentMethodId>>::of(saved.value->id());
}

// What the player's apps are told (today's notifyBalanceUpdated in the handler, DepositAPI.cpp:1338-1362):
// an approval with the credited amount and the bonuses, a decline without; the other statuses nothing.
std::optional<BillingFailure> notifyPlayer(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  if (row.type_id() == billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider)
  {
    return events::balanceUpdated(tx,
                                  settings,
                                  expectValid(BalanceUpdatedValidator::create(BalanceUpdated::Fields{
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
  const std::optional<billing_api::CentsOrZero> credited = payments::centsOrZero(row.amount().value());
  if (!credited)
  {
    return internal("MonoFop: an approved amount is negative: " + std::to_string(row.amount().value()));
  }
  const FundsOrZero delta = expectValid(FundsOrZeroValidator::create(FundsOrZero::Fields{
                                          .money_type_id = row.money_type_id(),
                                          .currency_id   = row.currency_id(),
                                          .amount        = *credited,
                                        }),
                                        "FundsOrZero");
  return events::balanceUpdated(tx,
                                settings,
                                expectValid(BalanceUpdatedValidator::create(BalanceUpdated::Fields{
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
Outcome<std::optional<std::string>> appendStatus(Billing& billing,
                                                 BillingTx& tx,
                                                 const boxpp::Uuid& transactionUuid,
                                                 std::int64_t requestedCents,
                                                 billing_api::TransactionType newType,
                                                 const MonoFopInvoiceWebhook& webhook,
                                                 const std::string& body) noexcept
{
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, transactionUuid);
  if (!latest.ok())
  {
    return Outcome<std::optional<std::string>>::fail(*latest.failure);
  }
  if (!*latest.value)
  {
    return Outcome<std::optional<std::string>>::fail(badRequest("No transaction found by uuid: " + transactionUuid.value()));
  }
  const PaymentTransactionData& previous = **latest.value;
  // Webhooks may come out of order: the strict table refuses any step it doesn't expect.
  if (!isTrueDepositStatusOrder(previous.type_id(), newType))
  {
    // TODO(billing): the text always names DepositWebhookApprovedByPaymentProvider, whatever the status
    // (bug #5); kept. Today: MonoFopPp.cpp:116-121.
    return Outcome<std::optional<std::string>>::fail(badRequest("incorrect transaction order from " + billing_api::toStringStd(previous.type_id()) +
                                                                " to DepositWebhookApprovedByPaymentProvider: " + transactionUuid.value()));
  }
  // Monobank reports what was paid in UAH whatever the invoice's currency, and its rate isn't ours: the player
  // is credited the amount they requested (today's comment, MonoFopPp.cpp:124-130), in the latest row's money.
  // TODO(billing): Monobank's amount is never compared with it (bug #6): a partial payment credits in full; kept.
  const Outcome<std::int64_t> converted = billing.exchange().toBase(requestedCents, previous.currency_id());
  if (!converted.ok())
  {
    const std::string errorText                    = "to base currency funds: " + converted.failure->description();
    const Outcome<PaymentTransactionData> recorded = recordConversionFailure(
      tx, billing.settings(), previous, previous.money_type_id(), previous.currency_id(), requestedCents, std::optional<std::string>(body), errorText);
    if (!recorded.ok())
    {
      return Outcome<std::optional<std::string>>::fail(*recorded.failure);
    }
    return Outcome<std::optional<std::string>>::of(errorText);
  }
  if (newType == billing_api::TransactionType::Invalid)
  {
    // TODO(billing): an unknown status passes the order check, then today's updateBalance throws on its
    // Invalid reason: 500 and Monobank retries forever (bug #4); kept (here 503, nothing written).
    // Today: MonoFopPp.cpp:721-725, BalanceController.cpp:604-607.
    return Outcome<std::optional<std::string>>::fail(
      internal("unknown MonoFop invoice status '" + webhook.status().value_or("") + "' for " + transactionUuid.value()));
  }
  const bool approved                                                     = newType == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
  const std::optional<billing_api::Cents> amount                          = payments::cents(*converted.value);
  const Outcome<std::optional<billing_api::PlayerPaymentMethodId>> method = paymentMethodOf(tx, previous, approved);
  if (!amount)
  {
    return Outcome<std::optional<std::string>>::fail(internal("MonoFop: a converted amount breaks its type: " + std::to_string(*converted.value)));
  }
  if (!method.ok())
  {
    return Outcome<std::optional<std::string>>::fail(*method.failure);
  }
  // The row being built: the latest row's fields (its fee included, as today) with what the webhook says.
  NewPaymentTransactionData::Fields fields = payments::nextRowFields(previous, newType);
  fields.currency_id                       = billing.exchange().baseCurrency();
  fields.amount                            = *amount;
  fields.player_payment_method_id          = *method.value;
  // TODO(billing): today an absent invoiceId is stored as ""; here no provider id.
  fields.payment_provider_transaction_id = payments::pspTxId(webhook.invoiceId().value_or(""));
  // Today the body re-serialised from its parsed JSON (MonoFopPp.cpp:196, 255); here as received.
  fields.payment_provider_response              = payments::payload(body);
  const Outcome<NewPaymentTransactionData> next = payments::newRow(fields);
  if (!next.ok())
  {
    return Outcome<std::optional<std::string>>::fail(*next.failure);
  }
  const Outcome<PaymentTransactionData> recorded = approved ? payments::record(tx,
                                                                               billing.settings(),
                                                                               *next.value,
                                                                               [](const PaymentTransactionData& row)
                                                                               {
                                                                                 return ledger::depositApproved(row, row.amount().value());
                                                                               })
                                                            : payments::record(tx, billing.settings(), *next.value);
  if (!recorded.ok())
  {
    return Outcome<std::optional<std::string>>::fail(*recorded.failure);
  }
  if (const std::optional<BillingFailure> notified = notifyPlayer(tx, billing.settings(), *recorded.value))
  {
    return Outcome<std::optional<std::string>>::fail(*notified);
  }
  return Outcome<std::optional<std::string>>::of(std::nullopt);
}

} // namespace

std::optional<BillingFailure> depositWebhook(Billing& billing, const boxpp::HttpRequest& request) noexcept
{
  const std::optional<MonoFopSettings>& settings = billing.settings().providers().mono_fop();
  if (!settings)
  {
    return internal("MonoFop is not configured");
  }
  // TODO(billing): review — changed from today: the signature is checked first, before the body is read and
  // the deposit looked up; today the uuid lookup came first, so an unsigned request learned whether a uuid
  // exists (bug #7). What passes is the same. Today: MonoFopPp.cpp:72-109.
  const std::optional<std::string_view> sign = request.header("x-sign");
  if (!sign)
  {
    return badRequest("Invalid header provided, no 'X-Sign' is found");
  }
  const Outcome<std::string> publicKey = fetchPublicKey(billing, *settings);
  if (!publicKey.ok())
  {
    return *publicKey.failure;
  }
  // TODO(billing): review — changed from today: X-Sign is verified over the body as received; today over the
  // body parsed and serialised again (insertion order kept, nlohmann's escaping), so a webhook whose bytes
  // differ from that (escaped Cyrillic in `destination`, "\/", spacing, number formats) failed with 400
  // although Monobank signed it (bug #1). Today: MonoFopPp.cpp:613-618.
  if (!verifySignature(*sign, *publicKey.value, request.body()))
  {
    return badRequest("Signature check failed");
  }
  if (nlohmann::json::parse(request.body(), nullptr, false).is_discarded())
  {
    return badRequest("the body is not JSON");
  }
  const boxpp::CreateResult<MonoFopInvoiceWebhook> webhook = modelOfJson<MonoFopInvoiceWebhook, MonoFopInvoiceWebhookValidator>(request.body());
  if (!webhook.model)
  {
    // Today a JSON body that isn't an object, or a field that isn't a string, threw: 500.
    return internal("MonoFop webhook: " + webhook.error.value_or("not an invoice"));
  }
  const std::string uuidText                  = transactionUuidText(webhook.model->destination().value_or(""));
  const std::optional<boxpp::Uuid> parsedUuid = boxpp::Uuid::create(uuidText).value;
  if (!parsedUuid)
  {
    return badRequest("No transaction found by uuid: " + uuidText);
  }
  const boxpp::Uuid transactionUuid = *parsedUuid;
  // TODO(billing): the uuid is looked up without the provider (bug #7): a signed webhook whose destination
  // names another provider's deposit acts on it; kept. Today: MonoFopPp.cpp:72-97.
  const Outcome<std::optional<PaymentTransactionData>> requested = billing.storage().read<std::optional<PaymentTransactionData>>(
    [&transactionUuid](BillingTx& tx)
    {
      return storage::firstRowOfType(tx, transactionUuid, billing_api::TransactionType::DepositRequestedByPlayer);
    });
  if (!requested.ok())
  {
    return *requested.failure;
  }
  if (!*requested.value)
  {
    return badRequest("No transaction found by uuid: " + uuidText);
  }
  const std::int64_t requestedCents                 = (*requested.value)->amount().value();
  const billing_api::TransactionType newType        = transactionTypeOf(webhook.model->status().value_or(""));
  const MonoFopInvoiceWebhook& invoice              = *webhook.model;
  const std::string& body                           = request.body();
  const Outcome<std::optional<std::string>> written = billing.storage().write<std::optional<std::string>>(
    [&](BillingTx& tx)
    {
      return appendStatus(billing, tx, transactionUuid, requestedCents, newType, invoice, body);
    });
  if (!written.ok())
  {
    return *written.failure;
  }
  if (written.value && *written.value)
  {
    return internal(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, **written.value);
  }
  ledger::deliverFor(billing.storage(), billing.ledger(), transactionUuid);
  return std::nullopt;
}

} // namespace billing::providers::monofop
