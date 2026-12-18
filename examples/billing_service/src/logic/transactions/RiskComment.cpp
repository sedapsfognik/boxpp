#include "logic/transactions/RiskComment.hpp"

#include <nlohmann/json.hpp>

namespace billing::transactions
{

namespace
{

using json = nlohmann::json;

// A non-empty string field of an object (RiskReviewUtils.h:12-25).
std::optional<std::string> getStringField(const json& object, const char* key) noexcept
{
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string())
  {
    return std::nullopt;
  }

  const std::string* const value = found->get_ptr<const std::string*>();
  if (!value || value->empty())
  {
    return std::nullopt;
  }

  return *value;
}

} // namespace

std::optional<std::string> getRiskReviewComment(const std::string& response) noexcept
{
  if (response.empty())
  {
    return std::nullopt;
  }

  const json payload = json::parse(response, nullptr, false);
  if (payload.is_discarded())
  {
    return std::nullopt;
  }

  const bool oneObjectArray = payload.is_array() && payload.size() == 1 && payload.at(0).is_object();
  if (!oneObjectArray && !payload.is_object())
  {
    return std::nullopt;
  }

  const json& object                           = oneObjectArray ? payload.at(0) : payload;
  const std::optional<std::string> stringField = getStringField(object, "stage");
  if (!stringField || *stringField != "risk_manager_review")
  {
    return std::nullopt;
  }

  if (const std::optional<std::string> comment = getStringField(object, "comment"))
  {
    return comment;
  }

  const auto entries = object.find("entries");
  if (entries == object.end() || !entries->is_array())
  {
    return std::nullopt;
  }

  for (auto entry = entries->rbegin(); entry != entries->rend(); ++entry)
  {
    if (!entry->is_object())
    {
      continue;
    }

    if (const std::optional<std::string> text = getStringField(*entry, "text"))
    {
      return text;
    }
  }

  return std::nullopt;
}

} // namespace billing::transactions
