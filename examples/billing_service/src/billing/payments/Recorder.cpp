#include "billing/payments/Recorder.hpp"

#include "billing/events/Events.hpp"
#include "billing/storage/BillingTx.hpp"

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::payments
{

boxpp::ServiceResult<PaymentTransactionData>
record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row, const LedgerEffect& effect) noexcept
{
  const boxpp::StorageResult<PaymentTransactionData> stored = tx.appendRow(row);
  if (!stored.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(stored));
  }

  if (const std::optional<boxpp::ServiceError> evented = events::rowRecorded(tx, settings, *stored.value))
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*evented);
  }

  const ledger::LedgerPosting posting = effect ? effect(*stored.value) : ledger::LedgerPosting{};
  if (posting)
  {
    if (const std::optional<boxpp::ServiceError> owed = posting(tx))
    {
      return boxpp::ServiceResult<PaymentTransactionData>::ofError(*owed);
    }
  }

  return boxpp::ServiceResult<PaymentTransactionData>::of(*stored.value);
}

boxpp::ServiceResult<PaymentTransactionData> record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept
{
  return record(tx, settings, row, LedgerEffect{});
}

} // namespace billing::payments
