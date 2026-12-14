#include "billing/providers/payplace/PayplaceCallbackFields.hpp"

namespace billing::providers::payplace
{

namespace
{

/// The member `key` of an object, nullptr when the value isn't an object or has no such member.
const nlohmann::json* memberOf(const nlohmann::json* object, std::string_view key) noexcept
{
  if (object == nullptr || !object->is_object())
  {
    return nullptr;
  }
  const nlohmann::json::const_iterator found = object->find(std::string(key));
  return found == object->end() ? nullptr : &*found;
}

} // namespace

std::optional<std::string> relationshipId(const nlohmann::json& document, std::string_view relationship) noexcept
{
  const nlohmann::json* data          = memberOf(&document, "data");
  const nlohmann::json* relationships = memberOf(data, "relationships");
  const nlohmann::json* related       = memberOf(memberOf(relationships, relationship), "data");
  const nlohmann::json* id            = memberOf(related, "id");
  if (id == nullptr || !id->is_string())
  {
    return std::nullopt;
  }
  return id->get<std::string>();
}

std::optional<std::string> payoutCardNumber(const nlohmann::json& document) noexcept
{
  const nlohmann::json* attributes = memberOf(memberOf(&document, "data"), "attributes");
  const nlohmann::json* number     = memberOf(memberOf(attributes, "fields"), "card_number");
  if (number == nullptr || !number->is_string())
  {
    return std::nullopt;
  }
  return number->get<std::string>();
}

std::optional<nlohmann::json> storedAttribute(const nlohmann::json& document, std::string_view name) noexcept
{
  const nlohmann::json* attributes = memberOf(memberOf(&document, "data"), "attributes");
  const nlohmann::json* value      = memberOf(attributes, name);
  if (value == nullptr || value->is_null())
  {
    return std::nullopt;
  }
  return *value;
}

} // namespace billing::providers::payplace
