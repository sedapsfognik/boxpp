#include "logic/withdrawals/WithdrawalRows.hpp"

#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"

namespace billing::withdrawals
{

boxpp::ServiceResult<NewPaymentTransactionData> getDecisionRow(const PaymentTransactionData& from,
                                                               billing_api::TransactionType type,
                                                               std::int64_t fee,
                                                               std::int64_t countryTax,
                                                               const std::optional<std::string>& response) noexcept
{
  const std::optional<billing_api::CentsOrZero> feeCents = payments::getCentsOrZero(fee);
  const std::optional<billing_api::CentsOrZero> taxCents = payments::getCentsOrZero(countryTax);
  if (!feeCents || !taxCents)
  {
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(internal("a withdrawal row's fee or tax is negative"));
  }

  NewPaymentTransactionData::Fields fields = payments::getNextRowFields(from, type);
  fields.fee                               = *feeCents;
  fields.countryTax                        = *taxCents;
  fields.pspResponse                       = response ? std::optional<billing_api::PspPayload>(payments::getPayload(*response)) : std::nullopt;
  return payments::getNewRow(fields);
}

} // namespace billing::withdrawals
