#include "billing/withdrawals/WithdrawalRows.hpp"

#include "billing/core/ServiceErrors.hpp"
#include "billing/payments/Rows.hpp"

namespace billing::withdrawals
{

boxpp::ServiceResult<NewPaymentTransactionData> decisionRow(const PaymentTransactionData& from,
                                                            billing_api::TransactionType type,
                                                            std::int64_t fee,
                                                            std::int64_t countryTax,
                                                            const std::optional<std::string>& response) noexcept
{
  const std::optional<billing_api::CentsOrZero> feeCents = payments::centsOrZero(fee);
  const std::optional<billing_api::CentsOrZero> taxCents = payments::centsOrZero(countryTax);
  if (!feeCents || !taxCents)
  {
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(internal("a withdrawal row's fee or tax is negative"));
  }

  NewPaymentTransactionData::Fields fields = payments::nextRowFields(from, type);
  fields.fee                               = *feeCents;
  fields.country_tax                       = *taxCents;
  fields.psp_response                      = response ? std::optional<billing_api::PspPayload>(payments::payload(*response)) : std::nullopt;
  return payments::newRow(fields);
}

} // namespace billing::withdrawals
