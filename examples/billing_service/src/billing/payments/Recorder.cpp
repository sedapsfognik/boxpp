#include "billing/payments/Recorder.hpp"

#include "billing/events/Events.hpp"
#include "billing/storage/Outboxes.hpp"
#include "billing/storage/PaymentRows.hpp"

namespace billing::payments
{

Outcome<PaymentTransactionData>
record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row, const LedgerEffect& effect) noexcept
{
  const Outcome<PaymentTransactionData> stored = storage::appendRow(tx, row);
  if (!stored.ok())
  {
    return stored;
  }
  if (const std::optional<BillingFailure> evented = events::rowRecorded(tx, settings, *stored.value))
  {
    return Outcome<PaymentTransactionData>::fail(*evented);
  }
  if (effect)
  {
    if (const std::optional<NewLedgerPostingData> posting = effect(*stored.value))
    {
      const Outcome<billing_api::OutboxRowId> owed = storage::addLedgerPosting(tx, *posting);
      if (!owed.ok())
      {
        return Outcome<PaymentTransactionData>::fail(*owed.failure);
      }
    }
  }
  return stored;
}

Outcome<PaymentTransactionData> record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept
{
  return record(tx, settings, row, LedgerEffect{});
}

} // namespace billing::payments
