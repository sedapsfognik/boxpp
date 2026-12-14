#include "ledger/core/StableText.hpp"

#include "generated/cpp/enums/AccountTypeConversions.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/MoneyTypeConversions.hpp"

namespace ledger
{

std::string stableText(const MoneyConfig& moneyConfig) noexcept
{
  return std::to_string(ledger_api::toInt(moneyConfig.money_type_id())) + "/" + std::to_string(ledger_api::toInt(moneyConfig.currency_id()));
}

std::string stableText(const Account& account) noexcept
{
  const std::string text = "type=" + std::to_string(ledger_api::toInt(account.type_id())) + " owner=" + std::to_string(account.owner_id().value()) +
                           " unit=" + std::to_string(ledger_api::toInt(account.money_type_id())) + "/" +
                           std::to_string(ledger_api::toInt(account.currency_id()));
  return account.ref().value().empty() ? text : text + " ref=" + account.ref().value();
}

} // namespace ledger
