#include "billing/providers/fourbill/FourBillWebhookSupport.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/events/Events.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "generated/cpp/models/requests/TransactionPathValidator.hpp"

#include <boxpp/EnumConversions.hpp>

namespace billing::providers::fourbill
{

Outcome<std::optional<PaymentTransactionData>> latestRowOf(const Billing& billing, const boxpp::Uuid& transactionUuid) noexcept
{
  return billing.storage().read<std::optional<PaymentTransactionData>>(
    [&](BillingTx& tx)
    {
      return storage::latestRow(tx, transactionUuid);
    });
}

std::string nudgeText(const boxpp::Uuid& transactionUuid) noexcept
{
  return jsonOf<TransactionPath, TransactionPathValidator>(expectValid(TransactionPathValidator::create(TransactionPath::Fields{
                                                                         .transaction_uuid = transactionUuid,
                                                                       }),
                                                                       "TransactionPath"));
}

std::optional<billing_api::Currency> currencyOf(const std::optional<std::string>& code) noexcept
{
  if (!code)
  {
    return std::nullopt;
  }
  return boxpp::fromString<billing_api::Currency>(*code);
}

std::optional<FundsOrZero> baseDelta(const Billing& billing, std::int64_t cents) noexcept
{
  const std::optional<billing_api::CentsOrZero> amount = payments::centsOrZero(cents);
  if (!amount)
  {
    return std::nullopt;
  }
  return expectValid(FundsOrZeroValidator::create(FundsOrZero::Fields{
                       .money_type_id = billing_api::MoneyType::RealMoney,
                       .currency_id   = billing.settings().base_currency(),
                       .amount        = *amount,
                     }),
                     "FundsOrZero");
}

std::optional<BillingFailure> notifyPlayer(BillingTx& tx,
                                           const Billing& billing,
                                           const PaymentTransactionData& row,
                                           billing_api::UpdateBalanceReason reason,
                                           const std::optional<FundsOrZero>& delta,
                                           bool bonusesUpdated) noexcept
{
  const BalanceUpdated notification = expectValid(BalanceUpdatedValidator::create(BalanceUpdated::Fields{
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
  return events::balanceUpdated(tx, billing.settings(), notification);
}

} // namespace billing::providers::fourbill
