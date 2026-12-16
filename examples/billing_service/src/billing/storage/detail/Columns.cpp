#include "billing/storage/detail/Columns.hpp"

#include <nlohmann/json.hpp>

namespace billing::storage
{

namespace
{

using json = nlohmann::json;

} // namespace

std::vector<std::int64_t> typeIds(const std::vector<billing_api::TransactionType>& types) noexcept
{
  std::vector<std::int64_t> ids;
  for (const billing_api::TransactionType type : types)
  {
    ids.push_back(enumColumn(type));
  }

  return ids;
}

std::optional<std::vector<billing_api::CentsOrZero>> centsArray(const std::string& text) noexcept
{
  const json parsed = json::parse(text, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_array())
  {
    return std::nullopt;
  }

  std::vector<billing_api::CentsOrZero> amounts;
  for (const json& item : parsed)
  {
    if (!item.is_number_integer())
    {
      return std::nullopt;
    }

    const std::optional<billing_api::CentsOrZero> amount = billing_api::CentsOrZero::create(item.get<std::int64_t>()).value;
    if (!amount)
    {
      return std::nullopt;
    }

    amounts.push_back(*amount);
  }

  return amounts;
}

std::string centsArrayText(const std::vector<billing_api::CentsOrZero>& amounts) noexcept
{
  json array = json::array();
  for (const billing_api::CentsOrZero& amount : amounts)
  {
    array.push_back(amount.value());
  }

  return array.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds> microsecondsNow() noexcept
{
  return std::chrono::time_point_cast<std::chrono::microseconds>(std::chrono::system_clock::now());
}

} // namespace billing::storage
