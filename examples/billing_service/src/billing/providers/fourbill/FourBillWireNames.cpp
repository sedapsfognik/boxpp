#include "billing/providers/fourbill/FourBillWireNames.hpp"

#include <nlohmann/json.hpp>

namespace billing::providers::fourbill
{

namespace
{

// `object`'s key `from` renamed `to`, when it is an object that has it.
void renameKey(nlohmann::json& object, const std::string& from, const std::string& to) noexcept
{
  if (!object.is_object())
  {
    return;
  }
  const auto found = object.find(from);
  if (found == object.end())
  {
    return;
  }
  nlohmann::json value = *found;
  object.erase(found);
  object.erase(to);
  object.emplace(to, std::move(value));
}

std::string textOf(const nlohmann::json& document) noexcept
{
  return document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// The JSON's `response` member with its key `from` renamed `to`; the text as it is when it isn't JSON.
std::string renamedInResponse(const std::string& json, const std::string& from, const std::string& to) noexcept
{
  nlohmann::json document = nlohmann::json::parse(json, nullptr, false);
  if (document.is_discarded() || !document.is_object())
  {
    return json;
  }
  const auto response = document.find("response");
  if (response == document.end())
  {
    return json;
  }
  renameKey(*response, from, to);
  return textOf(document);
}

} // namespace

std::string requestToWire(const std::string& modelJson) noexcept
{
  nlohmann::json document = nlohmann::json::parse(modelJson, nullptr, false);
  if (document.is_discarded() || !document.is_object())
  {
    return modelJson;
  }
  renameKey(document, "payer", "fields");
  return textOf(document);
}

std::string answerFromWire(const std::string& wireJson) noexcept
{
  return renamedInResponse(wireJson, "fields", "payer");
}

std::string answerToWire(const std::string& modelJson) noexcept
{
  return renamedInResponse(modelJson, "payer", "fields");
}

} // namespace billing::providers::fourbill
