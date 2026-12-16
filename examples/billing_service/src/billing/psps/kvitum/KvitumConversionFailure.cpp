#include "billing/psps/kvitum/KvitumConversionFailure.hpp"

#include "billing/core/ServiceErrors.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"

namespace billing::psps::kvitum
{

boxpp::ServiceResult<PaymentTransactionData> recordConversionFailure(BillingTx& tx,
                                                                     const BillingSettings& settings,
                                                                     const PaymentTransactionData& previous,
                                                                     billing_api::Currency currency,
                                                                     std::int64_t cents,
                                                                     const std::string& request,
                                                                     const std::string& errorText) noexcept
{
  const std::optional<billing_api::Cents> amount     = payments::cents(cents);
  const std::optional<billing_api::CentsOrZero> zero = payments::centsOrZero(0);
  if (!amount || !zero)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(internal("a conversion failure's amount is not Cents: " + std::to_string(cents)));
  }

  NewPaymentTransactionData::Fields fields                  = payments::nextRowFields(previous, billing_api::TransactionType::DepositCurrencyConversionFailed);
  fields.currency_id                                        = currency;
  fields.amount                                             = *amount;
  fields.fee                                                = *zero;
  fields.country_tax                                        = *zero;
  fields.psp_id                                             = billing_api::PspId::Kvitum;
  fields.player_payment_method_id                           = std::nullopt;
  fields.request_to_psp                                     = payments::payload(request);
  fields.psp_response                                       = payments::payload(errorText);
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  return payments::record(tx, settings, *row.value);
}

} // namespace billing::psps::kvitum
