#include "billing/psps/gumballpay/GumBallPayRows.hpp"

#include "billing/core/ServiceErrors.hpp"
#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"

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
  const std::optional<billing_api::Cents> amount      = payments::cents(cents);
  const std::optional<billing_api::CentsOrZero> noFee = payments::centsOrZero(0);
  if (!amount || !noFee)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      internal("GumBallPay: a conversion failure's amount breaks its type: " + std::to_string(cents)));
  }

  // The row being built: the previous row's fields with what this step changes.
  NewPaymentTransactionData::Fields fields                  = payments::nextRowFields(previous, billing_api::TransactionType::DepositCurrencyConversionFailed);
  fields.money_type_id                                      = moneyType;
  fields.currency_id                                        = currency;
  fields.amount                                             = *amount;
  fields.fee                                                = *noFee;
  fields.player_payment_method_id                           = std::nullopt;
  fields.psp_transaction_id                                 = pspOrderId ? payments::pspTxId(*pspOrderId) : std::nullopt;
  fields.request_to_psp                                     = request ? std::optional<billing_api::PspPayload>(payments::payload(*request)) : std::nullopt;
  fields.psp_response                                       = payments::payload(response);
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  return payments::record(tx, settings, *row.value);
}

} // namespace billing::psps::gumballpay
