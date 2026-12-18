#include "billing/events/Events.hpp"

#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/events/FiscalReceiptRequestedValidator.hpp"
#include "generated/cpp/models/events/PaymentTransactionRecordedValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "storage/BillingTx.hpp"

namespace billing::events
{

std::optional<boxpp::ServiceError> rowRecorded(BillingTx& tx, const BillingSettings& settings, const PaymentTransactionData& row) noexcept
{
  const PaymentTransactionRecorded event = expectValid(PaymentTransactionRecordedValidator::create({.row = row}), "PaymentTransactionRecorded");
  return tx.getEventsAtLeastOnce().publish(
    settings.events_exchange(), settings.transaction_events_routing_key(), getJson<PaymentTransactionRecorded, PaymentTransactionRecordedValidator>(event));
}

std::optional<boxpp::ServiceError> balanceUpdated(BillingTx& tx, const BillingSettings& settings, const BalanceUpdated& event) noexcept
{
  return tx.getEventsAtLeastOnce().publish(
    settings.events_exchange(), settings.balance_events_routing_key(), getJson<BalanceUpdated, BalanceUpdatedValidator>(event));
}

std::optional<boxpp::ServiceError> fiscalReceiptRequested(BillingTx& tx, const BillingSettings& settings, const std::string& requestJson) noexcept
{
  const boxpp::CreateResult<FiscalReceiptRequested> event = FiscalReceiptRequestedValidator::create({.request = requestJson});
  if (!event.model)
  {
    return internal("a fiscal receipt request isn't JSON: " + event.error.value_or(""));
  }

  return tx.getEventsAtLeastOnce().publish(
    settings.events_exchange(), settings.fiscal_receipts_routing_key(), getJson<FiscalReceiptRequested, FiscalReceiptRequestedValidator>(*event.model));
}

} // namespace billing::events
