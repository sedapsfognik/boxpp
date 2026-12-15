#include "ledger/core/JsonText.hpp"

#include "AccountValidator.hpp"
#include "MoneyConfigValidator.hpp"

#include <boxpp/adapters/json/NlohmannJsonWriterRegistration.hpp>
#include <boxpp/model/WriteResult.hpp>
#include <nlohmann/json.hpp>

namespace ledger
{

namespace
{

// What a valid model writes; a model that can't be written (it always can) is "{}".
std::string compactJson(const boxpp::WriteResult<nlohmann::json>& written) noexcept
{
  return written.data ? written.data->dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) : std::string("{}");
}

} // namespace

std::string jsonText(const MoneyConfig& moneyConfig) noexcept
{
  boxpp::ensureNlohmannJsonWriterRegistered();
  return compactJson(MoneyConfigValidator::write<nlohmann::json>(moneyConfig, "application/json"));
}

std::string jsonText(const Account& account) noexcept
{
  boxpp::ensureNlohmannJsonWriterRegistered();
  return compactJson(AccountValidator::write<nlohmann::json>(account, "application/json"));
}

} // namespace ledger
