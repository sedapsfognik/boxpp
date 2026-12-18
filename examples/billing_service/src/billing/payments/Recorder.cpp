#include "billing/payments/Recorder.hpp"

#include "billing/events/Events.hpp"
#include "storage/BillingTx.hpp"

#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::payments
{

boxpp::ServiceResult<PaymentTransactionData>
record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row, const LedgerEffect& effect) noexcept
{
  const auto stored = TRY(tx.appendRow(row));

  TRY(events::rowRecorded(tx, settings, stored));

  const ledger::LedgerPosting posting = effect ? effect(stored) : ledger::LedgerPosting{};
  if (posting)
  {
    TRY(posting(tx));
  }

  return boxpp::ServiceResult<PaymentTransactionData>::of(stored);
}

boxpp::ServiceResult<PaymentTransactionData> record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept
{
  return record(tx, settings, row, LedgerEffect{});
}

} // namespace billing::payments
