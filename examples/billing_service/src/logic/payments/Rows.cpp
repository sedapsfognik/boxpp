#include "logic/payments/Rows.hpp"

#include "generated/cpp/models/storage/NewPaymentTransactionDataValidator.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/Fatal.hpp>

namespace billing::payments
{

NewPaymentTransactionData::Fields getNextRowFields(const PaymentTransactionData& previous, billing_api::TransactionType type) noexcept
{
  return NewPaymentTransactionData::Fields{
    .uuid                  = previous.uuid(),
    .playerId              = previous.playerId(),
    .typeId                = type,
    .moneyTypeId           = previous.moneyTypeId(),
    .currencyId            = previous.currencyId(),
    .amount                = previous.amount(),
    .fee                   = previous.fee(),
    .countryTax            = previous.countryTax(),
    .resolutionId          = std::nullopt,
    .pspId                 = previous.pspId(),
    .playerPaymentMethodId = previous.playerPaymentMethodId(),
    .pspTransactionId      = std::nullopt,
    .requestToPsp          = std::nullopt,
    .pspResponse           = std::nullopt,
    .commentary            = std::nullopt,
  };
}

boxpp::ServiceResult<NewPaymentTransactionData> getNewRow(const NewPaymentTransactionData::Fields& fields) noexcept
{
  const boxpp::CreateResult<NewPaymentTransactionData> made = NewPaymentTransactionDataValidator::create(fields);
  if (!made.model)
  {
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(internal("a payment row breaks its model: " + made.error.value_or("")));
  }

  return boxpp::ServiceResult<NewPaymentTransactionData>::of(*made.model);
}

std::optional<billing_api::Cents> getCents(std::int64_t value) noexcept
{
  return billing_api::Cents::create(value).value;
}

std::optional<billing_api::CentsOrZero> getCentsOrZero(std::int64_t value) noexcept
{
  return billing_api::CentsOrZero::create(value).value;
}

billing_api::PspPayload getPayload(const std::string& text) noexcept
{
  static constexpr std::uint64_t limit              = 1048576;
  const std::string kept                            = text.size() <= limit ? text : std::string(boxpp::slice(text, 0, limit - 32)) + "…[cut by billing]";
  const std::optional<billing_api::PspPayload> made = billing_api::PspPayload::create(kept).value;
  if (!made)
  {
    boxpp::fatal("a cut payload is not a PspPayload");
  }

  return *made;
}

std::optional<billing_api::PspTxId> getPspTxId(const std::string& text) noexcept
{
  return billing_api::PspTxId::create(text).value;
}

} // namespace billing::payments
