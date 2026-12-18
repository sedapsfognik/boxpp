#include "psps/fourbill/FourBillWebhookSupport.hpp"

#include "billing/events/Events.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/requests/TransactionPathValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/payments/Rows.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <boxpp/EnumConversions.hpp>

namespace billing::psps::fourbill
{

boxpp::ServiceResult<std::optional<PaymentTransactionData>> getLatestRowOf(const BillingService& billing, const boxpp::Uuid& transactionUuid) noexcept
{
  return boxpp::ServiceResult<std::optional<PaymentTransactionData>>::of(billing.getStorage().getLatestRow(transactionUuid));
}

std::string nudgeText(const boxpp::Uuid& transactionUuid) noexcept
{
  return getJson<TransactionPath, TransactionPathValidator>(expectValid(TransactionPathValidator::create({
                                                                          .transaction_uuid = transactionUuid,
                                                                        }),
                                                                        "TransactionPath"));
}

std::optional<billing_api::Currency> getCurrency(const std::optional<std::string>& code) noexcept
{
  if (!code)
  {
    return std::nullopt;
  }

  return boxpp::fromString<billing_api::Currency>(*code);
}

std::optional<FundsOrZero> getBaseDelta(const BillingService& billing, std::int64_t cents) noexcept
{
  const std::optional<billing_api::CentsOrZero> amount = payments::getCentsOrZero(cents);
  if (!amount)
  {
    return std::nullopt;
  }

  return expectValid(FundsOrZeroValidator::create({
                       .money_type_id = billing_api::MoneyType::RealMoney,
                       .currency_id   = billing.getSettings().base_currency(),
                       .amount        = *amount,
                     }),
                     "FundsOrZero");
}

std::optional<boxpp::ServiceError> notifyPlayer(BillingTx& tx,
                                                const BillingService& billing,
                                                const PaymentTransactionData& row,
                                                billing_api::UpdateBalanceReason reason,
                                                const std::optional<FundsOrZero>& delta,
                                                bool bonusesUpdated) noexcept
{
  const BalanceUpdated notification = expectValid(BalanceUpdatedValidator::create({
                                                    .player_id         = row.player_id(),
                                                    .reason            = reason,
                                                    .transaction_uuid  = row.uuid(),
                                                    .psp_id            = row.psp_id(),
                                                    .delta             = delta,
                                                    .card_holder_name  = std::nullopt,
                                                    .phone_number      = std::nullopt,
                                                    .crypto_wallet     = std::nullopt,
                                                    .failure_reason_id = std::nullopt,
                                                    .resolution_id     = std::nullopt,
                                                    .bonuses_updated   = bonusesUpdated,
                                                  }),
                                                  "BalanceUpdated");

  return events::balanceUpdated(tx, billing.getSettings(), notification);
}

} // namespace billing::psps::fourbill
