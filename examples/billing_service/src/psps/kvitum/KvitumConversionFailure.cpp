#include "psps/kvitum/KvitumConversionFailure.hpp"

#include "billing/payments/Recorder.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"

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
  const std::optional<billing_api::Cents> amount     = payments::getCents(cents);
  const std::optional<billing_api::CentsOrZero> zero = payments::getCentsOrZero(0);
  if (!amount || !zero)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(internal("a conversion failure's amount is not Cents: " + std::to_string(cents)));
  }

  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(previous, billing_api::TransactionType::DepositCurrencyConversionFailed);
  fields.currencyId                        = currency;
  fields.amount                            = *amount;
  fields.fee                               = *zero;
  fields.countryTax                        = *zero;
  fields.pspId                             = billing_api::PspId::Kvitum;
  fields.playerPaymentMethodId             = std::nullopt;
  fields.requestToPsp                      = payments::getPayload(request);
  fields.pspResponse                       = payments::getPayload(errorText);
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  return payments::record(tx, settings, *row.value);
}

} // namespace billing::psps::kvitum
