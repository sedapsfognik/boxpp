#include "billing/psps/test/TestRows.hpp"

#include "billing/core/ServiceErrors.hpp"
#include "billing/payments/Rows.hpp"
#include "generated/cpp/enums/PspId.hpp"

namespace billing::psps::test
{

boxpp::ServiceResult<NewPaymentTransactionData> testRow(const boxpp::Uuid& uuid,
                                                        const billing_api::PlayerId& player,
                                                        billing_api::TransactionType type,
                                                        billing_api::MoneyType moneyType,
                                                        billing_api::Currency currency,
                                                        std::int64_t amount,
                                                        const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                        const std::optional<std::string>& pspTransactionId,
                                                        const std::optional<std::string>& request,
                                                        const std::optional<std::string>& response) noexcept
{
  const std::optional<billing_api::Cents> cents         = payments::cents(amount);
  const std::optional<billing_api::CentsOrZero> noCents = payments::centsOrZero(0);
  const std::optional<billing_api::PspTxId> pspTxId     = pspTransactionId ? payments::pspTxId(*pspTransactionId) : std::nullopt;
  if (!cents || !noCents || (pspTransactionId && !pspTxId))
  {
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(
      billing::internal("a Test payment row refused its amount " + std::to_string(amount) + " or its provider id"));
  }

  return payments::newRow(NewPaymentTransactionData::Fields{
    .uuid                     = uuid,
    .player_id                = player,
    .type_id                  = type,
    .money_type_id            = moneyType,
    .currency_id              = currency,
    .amount                   = *cents,
    .fee                      = *noCents,
    .country_tax              = *noCents,
    .resolution_id            = std::nullopt,
    .psp_id                   = billing_api::PspId::Test,
    .player_payment_method_id = method,
    .psp_transaction_id       = pspTxId,
    .request_to_psp           = request ? std::optional<billing_api::PspPayload>(payments::payload(*request)) : std::nullopt,
    .psp_response             = response ? std::optional<billing_api::PspPayload>(payments::payload(*response)) : std::nullopt,
    .commentary               = std::nullopt,
  });
}

} // namespace billing::psps::test
