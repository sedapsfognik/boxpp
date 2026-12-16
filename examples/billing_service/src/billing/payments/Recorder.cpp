#include "billing/payments/Recorder.hpp"

#include "billing/events/Events.hpp"
#include "billing/storage/BillingTx.hpp"

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::payments
{

boxpp::Outcome<PaymentTransactionData>
record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row, const LedgerEffect& effect) noexcept
{
  const boxpp::StorageResult<PaymentTransactionData> stored = tx.appendRow(row);
  if (!stored.ok())
  {
    return boxpp::Outcome<PaymentTransactionData>::fail(boxpp::failureOf(stored));
  }

  if (const std::optional<boxpp::Failure> evented = events::rowRecorded(tx, settings, *stored.value))
  {
    return boxpp::Outcome<PaymentTransactionData>::fail(*evented);
  }

  const ledger::LedgerPosting posting = effect ? effect(*stored.value) : ledger::LedgerPosting{};
  if (posting)
  {
    if (const std::optional<boxpp::Failure> owed = posting(tx))
    {
      return boxpp::Outcome<PaymentTransactionData>::fail(*owed);
    }
  }

  return boxpp::Outcome<PaymentTransactionData>::of(*stored.value);
}

boxpp::Outcome<PaymentTransactionData> record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept
{
  return record(tx, settings, row, LedgerEffect{});
}

} // namespace billing::payments
