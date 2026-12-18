#include "logic/deposits/CentsValues.hpp"

#include <algorithm>
#include <optional>
#include <string>

#include <boxpp/Fatal.hpp>

namespace billing::deposits
{

billing_api::Cents getAnyCents(std::int64_t value) noexcept
{
  const std::optional<billing_api::Cents> made = billing_api::Cents::create(value).value;
  if (!made)
  {
    boxpp::fatal("Cents refused " + std::to_string(value));
  }

  return *made;
}

billing_api::CentsOrZero getNonNegativeCents(std::int64_t value) noexcept
{
  const std::optional<billing_api::CentsOrZero> made = billing_api::CentsOrZero::create(std::max<std::int64_t>(value, 0)).value;
  if (!made)
  {
    boxpp::fatal("CentsOrZero refused " + std::to_string(value));
  }

  return *made;
}

} // namespace billing::deposits
