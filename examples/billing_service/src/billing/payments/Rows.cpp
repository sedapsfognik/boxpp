#include "billing/payments/Rows.hpp"

#include "billing/core/Failures.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionDataValidator.hpp"

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/Fatal.hpp>

namespace billing::payments
{

NewPaymentTransactionData::Fields nextRowFields(const PaymentTransactionData& previous, billing_api::TransactionType type) noexcept
{
  return NewPaymentTransactionData::Fields{
    .uuid                            = previous.uuid(),
    .player_id                       = previous.player_id(),
    .type_id                         = type,
    .money_type_id                   = previous.money_type_id(),
    .currency_id                     = previous.currency_id(),
    .amount                          = previous.amount(),
    .fee                             = previous.fee(),
    .country_tax                     = previous.country_tax(),
    .resolution_id                   = std::nullopt,
    .psp_id                          = previous.psp_id(),
    .player_payment_method_id        = previous.player_payment_method_id(),
    .payment_provider_transaction_id = std::nullopt,
    .request_to_payment_provider     = std::nullopt,
    .payment_provider_response       = std::nullopt,
    .commentary                      = std::nullopt,
  };
}

Outcome<NewPaymentTransactionData> newRow(const NewPaymentTransactionData::Fields& fields) noexcept
{
  const boxpp::CreateResult<NewPaymentTransactionData> made = NewPaymentTransactionDataValidator::create(fields);
  if (!made.model)
  {
    return Outcome<NewPaymentTransactionData>::fail(internal("a payment row breaks its model: " + made.error.value_or("")));
  }
  return Outcome<NewPaymentTransactionData>::of(*made.model);
}

std::optional<billing_api::Cents> cents(std::int64_t value) noexcept
{
  return billing_api::Cents::create(value).value;
}

std::optional<billing_api::CentsOrZero> centsOrZero(std::int64_t value) noexcept
{
  return billing_api::CentsOrZero::create(value).value;
}

billing_api::ProviderPayload payload(const std::string& text) noexcept
{
  static constexpr std::uint64_t limit                   = 1048576;
  const std::string kept                                 = text.size() <= limit ? text : std::string(boxpp::slice(text, 0, limit - 32)) + "…[cut by billing]";
  const std::optional<billing_api::ProviderPayload> made = billing_api::ProviderPayload::create(kept).value;
  if (!made)
  {
    boxpp::fatal("a cut payload is not a ProviderPayload");
  }
  return *made;
}

std::optional<billing_api::PspTxId> pspTxId(const std::string& text) noexcept
{
  return billing_api::PspTxId::create(text).value;
}

} // namespace billing::payments
