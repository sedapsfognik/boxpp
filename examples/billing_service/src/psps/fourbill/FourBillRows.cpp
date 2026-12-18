#include "psps/fourbill/FourBillRows.hpp"

#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"

namespace billing::psps::fourbill
{

namespace
{

std::optional<billing_api::PspPayload> getPayloadOf(const std::optional<std::string>& text) noexcept
{
  return text ? std::optional<billing_api::PspPayload>(payments::getPayload(*text)) : std::nullopt;
}

} // namespace

boxpp::ServiceResult<NewPaymentTransactionData> getNextRow(const PaymentTransactionData& previous,
                                                           billing_api::TransactionType type,
                                                           billing_api::MoneyType moneyType,
                                                           billing_api::Currency currency,
                                                           std::int64_t amountCents,
                                                           std::int64_t feeCents,
                                                           const std::optional<billing_api::PlayerPaymentMethodId>& paymentMethod,
                                                           const std::optional<std::string>& pspTransactionId,
                                                           const std::optional<std::string>& sent,
                                                           const std::optional<std::string>& received) noexcept
{
  const NewPaymentTransactionData::Fields next      = payments::getNextRowFields(previous, type);
  const std::optional<billing_api::Cents> amount    = payments::getCents(amountCents);
  const std::optional<billing_api::CentsOrZero> fee = payments::getCentsOrZero(feeCents);
  const std::optional<billing_api::CentsOrZero> tax = payments::getCentsOrZero(0);
  if (!amount || !fee || !tax)
  {
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(
      internal("a 4bill row's amount or fee is out of range: amount " + std::to_string(amountCents) + ", fee " + std::to_string(feeCents)));
  }

  const std::optional<billing_api::PspTxId> pspTxId = pspTransactionId ? payments::getPspTxId(*pspTransactionId) : std::nullopt;
  return payments::getNewRow(NewPaymentTransactionData::Fields{
    .uuid                  = next.uuid,
    .playerId              = next.playerId,
    .typeId                = type,
    .moneyTypeId           = moneyType,
    .currencyId            = currency,
    .amount                = *amount,
    .fee                   = *fee,
    .countryTax            = *tax,
    .resolutionId          = std::nullopt,
    .pspId                 = next.pspId,
    .playerPaymentMethodId = paymentMethod,
    .pspTransactionId      = pspTxId,
    .requestToPsp          = getPayloadOf(sent),
    .pspResponse           = getPayloadOf(received),
    .commentary            = std::nullopt,
  });
}

} // namespace billing::psps::fourbill
