#include "psps/house/InternalRows.hpp"

#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"

namespace billing::psps::house
{

boxpp::ServiceResult<NewPaymentTransactionData> getInternalRow(billing_api::PspId psp,
                                                               const boxpp::Uuid& uuid,
                                                               const billing_api::PlayerId& player,
                                                               billing_api::TransactionType type,
                                                               billing_api::MoneyType moneyType,
                                                               billing_api::Currency currency,
                                                               std::int64_t amount,
                                                               const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                               const std::optional<std::string>& request,
                                                               const std::optional<std::string>& response) noexcept
{
  const std::optional<billing_api::Cents> cents         = payments::getCents(amount);
  const std::optional<billing_api::CentsOrZero> noCents = payments::getCentsOrZero(0);
  if (!cents || !noCents)
  {
    return boxpp::ServiceResult<NewPaymentTransactionData>::ofError(billing::internal("an Internal payment row refused its amount " + std::to_string(amount)));
  }

  return payments::getNewRow(NewPaymentTransactionData::Fields{
    .uuid                     = uuid,
    .player_id                = player,
    .type_id                  = type,
    .money_type_id            = moneyType,
    .currency_id              = currency,
    .amount                   = *cents,
    .fee                      = *noCents,
    .country_tax              = *noCents,
    .resolution_id            = std::nullopt,
    .psp_id                   = psp,
    .player_payment_method_id = method,
    .psp_transaction_id       = std::nullopt,
    .request_to_psp           = request ? std::optional<billing_api::PspPayload>(payments::getPayload(*request)) : std::nullopt,
    .psp_response             = response ? std::optional<billing_api::PspPayload>(payments::getPayload(*response)) : std::nullopt,
    .commentary               = std::nullopt,
  });
}

} // namespace billing::psps::house
