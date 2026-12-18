#include "psps/house/ManualPayout.hpp"

#include "billing/ledger/LedgerRequests.hpp"
#include "billing/payments/Recorder.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "psps/house/InternalRows.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::psps::house
{

std::optional<boxpp::ServiceError> checkPspCurrency(BillingTx& tx, billing_api::PspId psp, billing_api::Currency currency, const std::string& noMatch) noexcept
{
  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = tx.getHintsOf(psp);
  if (!hintsOf.ok())
  {
    return boxpp::asServiceError(boxpp::errorOf(hintsOf));
  }

  // TODO(billing): today's code throws InternalErrorException(FundsInvalidCurrency) and its own catch-all
  // turns it into code 0, so the approval answers a bare 500; here an Internal failure without a code.
  // Today: InternalPp.cpp:71-82, 143-150; InternalCryptoPp.cpp:31-42, 88-97.
  if (hintsOf.value->empty())
  {
    return billing::internal("failed to determine payment provider currencies");
  }

  for (const PspHintsData& row : *hintsOf.value)
  {
    if (row.currencyId() == currency)
    {
      return std::nullopt;
    }
  }

  return billing::internal(noMatch);
}

boxpp::ServiceResult<PspAnswer> recordManualPayout(
  BillingTx& tx, const BillingSettings& settings, const WithdrawalContext& context, billing_api::PspId psp, const std::optional<std::string>& request) noexcept
{
  const PaymentTransactionData& originalRow = context.originalRow();

  // TODO(billing): the card holder, phone and crypto wallet today's code passes along aren't kept on the rows
  // (only today's PlayerTransaction observer event carried them, BalanceController.cpp:845-869); the event
  // billing records for a row doesn't carry them either. Today: InternalCryptoPp.cpp:56, 77.
  const boxpp::ServiceResult<NewPaymentTransactionData> internalRow = getInternalRow(psp,
                                                                                     originalRow.uuid(),
                                                                                     originalRow.playerId(),
                                                                                     billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
                                                                                     originalRow.moneyTypeId(),
                                                                                     originalRow.currencyId(),
                                                                                     originalRow.amount().value(),
                                                                                     originalRow.playerPaymentMethodId(),
                                                                                     request,
                                                                                     std::string());

  if (!internalRow.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*internalRow.error);
  }

  const boxpp::ServiceResult<PaymentTransactionData> acceptedRow = payments::record(tx, settings, *internalRow.value);
  if (!acceptedRow.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*acceptedRow.error);
  }

  const boxpp::ServiceResult<NewPaymentTransactionData> paid = getInternalRow(psp,
                                                                              originalRow.uuid(),
                                                                              originalRow.playerId(),
                                                                              billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
                                                                              originalRow.moneyTypeId(),
                                                                              originalRow.currencyId(),
                                                                              originalRow.amount().value(),
                                                                              originalRow.playerPaymentMethodId(),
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
  const std::int64_t fee   = originalRow.fee().value();
  const std::int64_t tax   = originalRow.countryTax().value();
  const std::int64_t total = originalRow.amount().value() + fee + tax;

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
