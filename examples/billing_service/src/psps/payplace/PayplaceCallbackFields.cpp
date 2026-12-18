#include "psps/payplace/PayplaceCallbackFields.hpp"

namespace billing::psps::payplace
{

namespace
{

/// The member `key` of an object, nullptr when the value isn't an object or has no such member.
const nlohmann::json* getMember(const nlohmann::json* object, std::string_view key) noexcept
{
  if (object == nullptr || !object->is_object())
  {
    return nullptr;
  }

  const nlohmann::json::const_iterator found = object->find(std::string(key));
  return found == object->end() ? nullptr : &*found;
}

} // namespace

std::optional<std::string> getRelationshipId(const nlohmann::json& document, std::string_view relationship) noexcept
{
  const nlohmann::json* member        = getMember(&document, "data");
  const nlohmann::json* relationships = getMember(member, "relationships");
  const nlohmann::json* related       = getMember(getMember(relationships, relationship), "data");
  const nlohmann::json* id            = getMember(related, "id");
  if (id == nullptr || !id->is_string())
  {
    return std::nullopt;
  }

  return id->get<std::string>();
}

std::optional<std::string> getPayoutCardNumber(const nlohmann::json& document) noexcept
{
  const nlohmann::json* member = getMember(getMember(&document, "data"), "attributes");
  const nlohmann::json* number = getMember(getMember(member, "fields"), "card_number");
  if (number == nullptr || !number->is_string())
  {
    return std::nullopt;
  }

  return number->get<std::string>();
}

std::optional<nlohmann::json> getStoredAttribute(const nlohmann::json& document, std::string_view name) noexcept
{
  const nlohmann::json* member = getMember(getMember(&document, "data"), "attributes");
  const nlohmann::json* value  = getMember(member, name);
  if (value == nullptr || value->is_null())
  {
    return std::nullopt;
  }

  return *value;
}

} // namespace billing::psps::payplace
