#include "billing/events/Events.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/storage/Outboxes.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/events/FiscalReceiptRequestedValidator.hpp"
#include "generated/cpp/models/events/PaymentTransactionRecordedValidator.hpp"
#include "generated/cpp/models/storage/NewEventOutboxDataValidator.hpp"

namespace billing::events
{

namespace
{

std::optional<BillingFailure> enqueue(BillingTx& tx, const std::string& routingKey, const std::string& payload) noexcept
{
  const std::optional<billing_api::ExternalRefId> key        = billing_api::ExternalRefId::create(routingKey).value;
  const std::optional<billing_api::ProviderPayload> contents = billing_api::ProviderPayload::create(payload).value;
  if (!key || !contents)
  {
    return internal("an event doesn't fit the outbox (routing key '" + routingKey + "')");
  }
  const Outcome<billing_api::OutboxRowId> added = storage::addEvent(tx,
                                                                    expectValid(NewEventOutboxDataValidator::create(NewEventOutboxData::Fields{
                                                                                  .routing_key = *key,
                                                                                  .payload     = *contents,
                                                                                }),
                                                                                "NewEventOutboxData"));
  return added.failure;
}

} // namespace

std::optional<BillingFailure> rowRecorded(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  const PaymentTransactionRecorded event =
    expectValid(PaymentTransactionRecordedValidator::create(PaymentTransactionRecorded::Fields{.row = row}), "PaymentTransactionRecorded");
  return enqueue(tx, settings.transaction_events_routing_key(), jsonOf<PaymentTransactionRecorded, PaymentTransactionRecordedValidator>(event));
}

std::optional<BillingFailure> balanceUpdated(BillingTx& tx, const BillingSettings& settings, const BalanceUpdated& event) noexcept
{
  return enqueue(tx, settings.balance_events_routing_key(), jsonOf<BalanceUpdated, BalanceUpdatedValidator>(event));
}

std::optional<BillingFailure> fiscalReceiptRequested(BillingTx& tx, const BillingSettings& settings, const std::string& requestJson) noexcept
{
  const boxpp::CreateResult<FiscalReceiptRequested> event = FiscalReceiptRequestedValidator::create(FiscalReceiptRequested::Fields{.request = requestJson});
  if (!event.model)
  {
    return internal("a fiscal receipt request isn't JSON: " + event.error.value_or(""));
  }
  return enqueue(tx, settings.fiscal_receipts_routing_key(), jsonOf<FiscalReceiptRequested, FiscalReceiptRequestedValidator>(*event.model));
}

} // namespace billing::events
