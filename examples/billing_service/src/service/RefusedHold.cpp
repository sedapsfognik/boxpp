#include "billing/payments/Recorder.hpp"
#include "generated/cpp/clients/LedgerServiceAdminClient.hpp"
#include "logic/payments/Rows.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/Uuid.hpp>

std::optional<boxpp::ServiceError> BillingService::closeRefusedHold(billing::BillingTx& tx,
                                                                    const BillingSettings& settings,
                                                                    const boxpp::OutboxCallData& call,
                                                                    const boxpp::Delivery& refusal) noexcept
{
  // The hold: the ledger's withdrawal request, ordered by the payment's uuid (billing/ledger/LedgerRequests).
  if (call.client() != billing_api::LedgerServiceAdminClient::kName || call.endpoint() != "httpAdminPostWithdrawalRequest" || !call.ordering_key())
  {
    return std::nullopt;
  }

  const std::optional<boxpp::Uuid> uuid = boxpp::Uuid::create(*call.ordering_key()).value;
  if (!uuid)
  {
    return std::nullopt;
  }

  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(*uuid);
  if (!latest.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(latest));
  }

  // Only a request still waiting: a manager may have acted on it meanwhile (the ledger then refuses that
  // action's posting too, and the outbox logs it).
  if (!*latest.value || (*latest.value)->type_id() != billing_api::TransactionType::WithdrawalRequestedByPlayer)
  {
    return std::nullopt;
  }

  NewPaymentTransactionData::Fields fields = billing::payments::nextRowFields(**latest.value, billing_api::TransactionType::WithdrawalRequestedByPlayerFailed);
  fields.psp_response                      = billing::payments::payload("the ledger refused the hold: " + refusal.reason().value_or("no reason"));
  const boxpp::ServiceResult<NewPaymentTransactionData> row = billing::payments::newRow(fields);
  if (!row.ok())
  {
    return row.error;
  }

  return billing::payments::record(tx, settings, *row.value).error;
}
