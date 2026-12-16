#include "billing/accounts/CardMaskOrder.hpp"

#include <algorithm>

#include <nlohmann/json.hpp>

namespace billing::accounts
{

namespace
{

using json = nlohmann::json;

// A string field of an object as today's value(key, "") reads it: "" when absent or not a string.
std::string textOf(const json& object, const char* key) noexcept
{
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string())
  {
    return std::string();
  }

  const std::string* const text = found->get_ptr<const std::string*>();
  return text ? *text : std::string();
}

std::optional<std::string> depositMask(const std::optional<std::string>& response) noexcept
{
  if (!response)
  {
    return std::nullopt;
  }

  const json parsed = json::parse(*response, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object())
  {
    return std::nullopt;
  }

  return textOf(parsed, "bin") + "+" + textOf(parsed, "last-four-digits");
}

} // namespace

std::vector<billing_api::CardMask> orderedCardMasks(const std::vector<billing_api::CardMask>& masks,
                                                    const std::optional<std::string>& latestDepositResponse) noexcept
{
  const std::optional<std::string> first = depositMask(latestDepositResponse);
  const auto found                       = first ? std::find_if(masks.begin(),
                                          masks.end(),
                                          [&first](const billing_api::CardMask& mask)
                                          {
                                            return mask.value() == *first;
                                          })
                                                 : masks.end();
  if (found == masks.end())
  {
    return masks;
  }

  std::vector<billing_api::CardMask> ordered{*found};
  for (auto mask = masks.begin(); mask != masks.end(); ++mask)
  {
    if (mask != found)
    {
      ordered.push_back(*mask);
    }
  }

  return ordered;
}

} // namespace billing::accounts
