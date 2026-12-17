#include "billing/psps/house/ManualPayout.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/psps/house/InternalRows.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"

#include <cstdint>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::house
{

std::optional<boxpp::ServiceError> checkPspCurrency(BillingTx& tx, billing_api::PspId psp, billing_api::Currency currency, const std::string& noMatch) noexcept
{
  const boxpp::StorageResult<std::vector<PspHintsData>> hints = tx.hintsOf(psp);
  if (!hints.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(hints));
  }

  // TODO(billing): today's code throws InternalErrorException(FundsInvalidCurrency) and its own catch-all
  // turns it into code 0, so the approval answers a bare 500; here an Internal failure without a code.
  // Today: InternalPp.cpp:71-82, 143-150; InternalCryptoPp.cpp:31-42, 88-97.
  if (hints.value->empty())
  {
    return billing::internal("failed to determine payment provider currencies");
  }

  for (const PspHintsData& row : *hints.value)
  {
    if (row.currency_id() == currency)
    {
      return std::nullopt;
    }
  }

  return billing::internal(noMatch);
}

boxpp::ServiceResult<PspAnswer> recordManualPayout(
  BillingTx& tx, const BillingSettings& settings, const WithdrawalContext& context, billing_api::PspId psp, const std::optional<std::string>& request) noexcept
{
  const PaymentTransactionData& original = context.original_row();
  // TODO(billing): the card holder, phone and crypto wallet today's code passes along aren't kept on the rows
  // (only today's PlayerTransaction observer event carried them, BalanceController.cpp:845-869); the event
  // billing records for a row doesn't carry them either. Today: InternalCryptoPp.cpp:56, 77.
  const boxpp::ServiceResult<NewPaymentTransactionData> accepted = internalRow(psp,
                                                                               original.uuid(),
                                                                               original.player_id(),
                                                                               billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
                                                                               original.money_type_id(),
                                                                               original.currency_id(),
                                                                               original.amount().value(),
                                                                               original.player_payment_method_id(),
                                                                               request,
                                                                               std::string());
  if (!accepted.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*accepted.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> acceptedRow = payments::record(tx, settings, *accepted.value);
  if (!acceptedRow.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*acceptedRow.error);
  }

  const boxpp::ServiceResult<NewPaymentTransactionData> paid = internalRow(psp,
                                                                           original.uuid(),
                                                                           original.player_id(),
                                                                           billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
                                                                           original.money_type_id(),
                                                                           original.currency_id(),
                                                                           original.amount().value(),
                                                                           original.player_payment_method_id(),
                                                                           std::nullopt,
                                                                           std::string());
  if (!paid.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*paid.error);
  }

  // TODO(billing): review — changed from today: the payout takes amount + fee + tax of the original request
  // from pending, what its request held; today it takes the amount only (the payout row's fee and tax are
  // empty), which leaves a fee or tax in pending for good. Today's requests hold no fee or tax, so the two
  // agree today. Today: InternalPp.cpp:120-139, InternalCryptoPp.cpp:66-86, BalanceController.cpp:343-352.
  const std::int64_t fee                                     = original.fee().value();
  const std::int64_t tax                                     = original.country_tax().value();
  const std::int64_t total                                   = original.amount().value() + fee + tax;
  const boxpp::ServiceResult<PaymentTransactionData> paidRow = payments::record(tx,
                                                                                settings,
                                                                                *paid.value,
                                                                                [total, fee, tax](const PaymentTransactionData& stored)
                                                                                {
                                                                                  return ledger::withdrawalPaid(stored, total, fee, tax);
                                                                                });

  if (!paidRow.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*paidRow.error);
  }

  const nlohmann::json answer = {
    {"id", paidRow.value->id().value()},
    {"uuid", paidRow.value->uuid().value()},
  };

  return boxpp::ServiceResult<PspAnswer>::of(expectValid(PspAnswerValidator::create({
                                                           .answer = answer.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                                                         }),
                                                         "PspAnswer"));
}

} // namespace billing::psps::house
