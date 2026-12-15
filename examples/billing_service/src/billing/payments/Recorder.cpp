#include "billing/payments/Recorder.hpp"

#include "billing/events/Events.hpp"
#include "billing/storage/BillingTx.hpp"

namespace billing::payments
{

boxpp::Outcome<PaymentTransactionData>
record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row, const LedgerEffect& effect) noexcept
{
  const boxpp::Outcome<PaymentTransactionData> stored = tx.appendRow(row);
  if (!stored.ok())
  {
    return stored;
  }
  if (const std::optional<boxpp::Failure> evented = events::rowRecorded(tx, settings, *stored.value))
  {
    return boxpp::Outcome<PaymentTransactionData>::fail(*evented);
  }
  if (effect)
  {
    if (const std::optional<NewLedgerPostingData> posting = effect(*stored.value))
    {
      const boxpp::Outcome<billing_api::OutboxRowId> owed = tx.addLedgerPosting(*posting);
      if (!owed.ok())
      {
        return boxpp::Outcome<PaymentTransactionData>::fail(*owed.failure);
      }
    }
  }
  return stored;
}

boxpp::Outcome<PaymentTransactionData> record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept
{
  return record(tx, settings, row, LedgerEffect{});
}

} // namespace billing::payments
