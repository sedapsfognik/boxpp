#include "support/RequestJson.hpp"

#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/MoneyTypeConversions.hpp"

namespace ledger::test
{

std::string moneyJson(const MoneyConfig& moneyConfig) noexcept
{
  return R"({"money_type_id":)" + std::to_string(ledger_api::toInt(moneyConfig.money_type_id())) + R"(,"currency_id":)" +
         std::to_string(ledger_api::toInt(moneyConfig.currency_id())) + "}";
}

std::string fundsJson(const MoneyConfig& moneyConfig, const std::int64_t amount) noexcept
{
  return R"({"money_type_id":)" + std::to_string(ledger_api::toInt(moneyConfig.money_type_id())) + R"(,"currency_id":)" +
         std::to_string(ledger_api::toInt(moneyConfig.currency_id())) + R"(,"amount":)" + std::to_string(amount) + "}";
}

std::string uuid(const std::uint64_t number) noexcept
{
  const std::string digits = std::to_string(number);
  return "00000000-0000-4000-8000-" + std::string(digits.size() < 12 ? 12 - digits.size() : 0, '0') + digits;
}

} // namespace ledger::test
