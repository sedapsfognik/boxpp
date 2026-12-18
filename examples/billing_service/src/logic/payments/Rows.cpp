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
    .uuid                     = previous.uuid(),
    .player_id                = previous.player_id(),
    .type_id                  = type,
    .money_type_id            = previous.money_type_id(),
    .currency_id              = previous.currency_id(),
    .amount                   = previous.amount(),
    .fee                      = previous.fee(),
    .country_tax              = previous.country_tax(),
    .resolution_id            = std::nullopt,
    .psp_id                   = previous.psp_id(),
    .player_payment_method_id = previous.player_payment_method_id(),
    .psp_transaction_id       = std::nullopt,
    .request_to_psp           = std::nullopt,
    .psp_response             = std::nullopt,
    .commentary               = std::nullopt,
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
