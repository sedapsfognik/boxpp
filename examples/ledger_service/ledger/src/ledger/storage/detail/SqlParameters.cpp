#include "ledger/storage/detail/SqlParameters.hpp"

namespace ledger::pg
{

std::string SqlParameters::add(const std::optional<std::string>& value, const std::string& type) noexcept
{
  values_.push_back(value);
  return "$" + std::to_string(values_.size()) + "::" + type;
}

std::string SqlParameters::number(const std::int64_t value) noexcept
{
  return add(std::to_string(value), "bigint");
}

std::string SqlParameters::text(const std::string& value) noexcept
{
  return add(value, "text");
}

std::string SqlParameters::flag(const bool value) noexcept
{
  return add(std::string(value ? "true" : "false"), "boolean");
}

std::vector<const char*> SqlParameters::pointers() const noexcept
{
  std::vector<const char*> pointers;
  pointers.reserve(values_.size());
  for (const std::optional<std::string>& value : values_)
  {
    pointers.push_back(value ? value->c_str() : nullptr);
  }
  return pointers;
}

std::int32_t SqlParameters::count() const noexcept
{
  return static_cast<std::int32_t>(values_.size()); // a posting has far fewer than 2^31 values
}

} // namespace ledger::pg
