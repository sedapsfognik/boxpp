#include "psps/gumballpay/GumBallPayRows.hpp"

#include "billing/payments/Recorder.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"

namespace billing::psps::gumballpay
{

boxpp::ServiceResult<PaymentTransactionData> recordConversionFailure(BillingTx& tx,
                                                                     const BillingSettings& settings,
                                                                     const PaymentTransactionData& previous,
                                                                     billing_api::MoneyType moneyType,
                                                                     billing_api::Currency currency,
                                                                     std::int64_t cents,
                                                                     const std::optional<std::string>& request,
                                                                     const std::string& response,
                                                                     const std::optional<std::string>& pspOrderId) noexcept
{
  const std::optional<billing_api::Cents> amount      = payments::getCents(cents);
  const std::optional<billing_api::CentsOrZero> noFee = payments::getCentsOrZero(0);
  if (!amount || !noFee)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      internal("GumBallPay: a conversion failure's amount breaks its type: " + std::to_string(cents)));
  }

  // The row being built: the previous row's fields with what this step changes.
  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(previous, billing_api::TransactionType::DepositCurrencyConversionFailed);
  fields.moneyTypeId                       = moneyType;
  fields.currencyId                        = currency;
  fields.amount                            = *amount;
  fields.fee                               = *noFee;
  fields.playerPaymentMethodId             = std::nullopt;
  fields.pspTransactionId                  = pspOrderId ? payments::getPspTxId(*pspOrderId) : std::nullopt;
  fields.requestToPsp                      = request ? std::optional<billing_api::PspPayload>(payments::getPayload(*request)) : std::nullopt;
  fields.pspResponse                       = payments::getPayload(response);
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  return payments::record(tx, settings, *row.value);
}

} // namespace billing::psps::gumballpay
