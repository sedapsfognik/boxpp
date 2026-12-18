#include "psps/payplace/PayplaceFiscal.hpp"

#include "billing/events/Events.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/MoneyTypeConversions.hpp"
#include "generated/cpp/models/psps/PayplaceFiscalFundsValidator.hpp"
#include "generated/cpp/models/psps/PayplaceFiscalReceiptValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"

namespace billing::psps::payplace
{

PayplaceFiscalFunds getFiscalFunds(billing_api::MoneyType moneyType, billing_api::Currency currency, std::int64_t cents) noexcept
{
  return expectValid(PayplaceFiscalFundsValidator::create({
                       .money_type      = static_cast<std::int32_t>(billing_api::toInt(moneyType)),
                       .currency        = static_cast<std::int32_t>(billing_api::toInt(currency)),
                       .currency_symbol = getCurrencySymbol(currency),
                       .amount          = cents,
                     }),
                     "PayplaceFiscalFunds");
}

std::string getCurrencySymbol(billing_api::Currency currency) noexcept
{
  switch (currency)
  {
    case billing_api::Currency::GBP:
      return "£";
    case billing_api::Currency::EUR:
      return "€";
    case billing_api::Currency::USD:
      return "$";
    case billing_api::Currency::TournamentChip:
      return "TC";
    case billing_api::Currency::PlayMoneyChip:
      return "PMC";
    case billing_api::Currency::UAH:
      return "₴";
    case billing_api::Currency::CastaCoin:
      return "★";
    case billing_api::Currency::KZT:
      return "₸";
    case billing_api::Currency::UZS:
      return "сўм";
    case billing_api::Currency::BRL:
      return "R$";
    case billing_api::Currency::ARS:
      return "ARS";
    case billing_api::Currency::USDT:
      return "₮";
  }

  return "E";
}

std::optional<boxpp::ServiceError> requestFiscalReceipt(BillingTx& tx, const BillingSettings& settings, const PayplaceFiscalReceipt& receipt) noexcept
{
  return events::fiscalReceiptRequested(tx, settings, getJson<PayplaceFiscalReceipt, PayplaceFiscalReceiptValidator>(receipt));
}

} // namespace billing::psps::payplace
