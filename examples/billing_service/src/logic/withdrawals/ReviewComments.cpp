#include "logic/withdrawals/ReviewComments.hpp"

#include "generated/cpp/enums/RiskManagerReviewActionConversions.hpp"
#include "generated/cpp/models/withdrawals/ReviewCommentValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <cctype>
#include <charconv>

#include <boxpp/CheckedAccess.hpp>
#include <nlohmann/json.hpp>

#include <string_view>
#include <system_error>

namespace billing::withdrawals
{

namespace
{

std::string getTextOf(const nlohmann::json& value) noexcept
{
  return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::optional<std::uint64_t> getTgManagerId(const nlohmann::json& value) noexcept
{
  if (const std::uint64_t* number = value.get_ptr<const std::uint64_t*>())
  {
    return *number;
  }

  if (const std::int64_t* number = value.get_ptr<const std::int64_t*>())
  {
    return *number >= 0 ? std::optional<std::uint64_t>(static_cast<std::uint64_t>(*number)) : std::nullopt;
  }

  if (const std::string* text = value.get_ptr<const std::string*>())
  {
    return getActorTgIdOfText(*text);
  }

  return std::nullopt;
}

// `node.value("text", "")`: today it throws (a 500) when `text` is there and isn't a string.
std::optional<std::string> getTextField(const nlohmann::json& node) noexcept
{
  const nlohmann::json::const_iterator text = node.find("text");
  if (text == node.end())
  {
    return std::string();
  }

  if (const std::string* value = text->get_ptr<const std::string*>())
  {
    return *value;
  }

  return std::nullopt;
}

boxpp::ServiceResult<std::optional<ReviewComment>>
getComment(const std::optional<std::uint64_t>& tgManagerId, const std::string& text, const nlohmann::json& canonical) noexcept
{
  return boxpp::ServiceResult<std::optional<ReviewComment>>::of(expectValid(ReviewCommentValidator::create({
                                                                              .tg_manager_id = tgManagerId,
                                                                              .text          = text,
                                                                              .canonical     = getTextOf(canonical),
                                                                            }),
                                                                            "ReviewComment"));
}

boxpp::ServiceResult<std::optional<ReviewComment>> notAString() noexcept
{
  // TODO(billing): review — changed from today: a comment whose `text` isn't a string threw a JSON
  // type_error (a 500); here it is a 400. Today: WithdrawalAPI.cpp:173, 186.
  return boxpp::ServiceResult<std::optional<ReviewComment>>::ofError(
    badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "comment text is not a string"));
}

// An object with an `entries` array (WithdrawalAPI.cpp:155-183).
boxpp::ServiceResult<std::optional<ReviewComment>> getCommentOfEntries(const nlohmann::json& entries, const std::string& operation) noexcept
{
  nlohmann::json kept    = entries;
  nlohmann::json* latest = nullptr;
  for (nlohmann::json::reverse_iterator entry = kept.rbegin(); entry != kept.rend(); ++entry)
  {
    if (entry->is_object())
    {
      latest = &*entry;
      break;
    }
  }

  if (kept.empty())
  {
    return getComment(std::nullopt, std::string(), nlohmann::json::object({{"entries", kept}}));
  }

  if (!latest)
  {
    return boxpp::ServiceResult<std::optional<ReviewComment>>::of(std::nullopt);
  }

  const std::optional<std::string> textField = getTextField(*latest);
  if (!textField)
  {
    return notAString();
  }

  (*latest)["op"]                            = operation; // safe: `latest` is an object
  const std::optional<std::uint64_t> manager = latest->contains("tg_manager_id") ? getTgManagerId(latest->at("tg_manager_id")) : std::nullopt;
  if (manager)
  {
    (*latest)["tg_manager_id"] = *manager; // safe: `latest` is an object
  }

  return getComment(manager, *textField, nlohmann::json::object({{"entries", kept}}));
}

} // namespace

std::string getReviewOperation(billing_api::RiskManagerReviewAction action) noexcept
{
  switch (action)
  {
    case billing_api::RiskManagerReviewAction::Approved:
      return "WithdrawalApprovedByRiskManager";
    case billing_api::RiskManagerReviewAction::Rejected:
      return "WithdrawalRejectedByRiskManager";
    case billing_api::RiskManagerReviewAction::Cancelled:
      return "WithdrawalCancelledByRiskManager";
  }

  return "WithdrawalCancelledByRiskManager";
}

bool reviewNeedsComment(billing_api::RiskManagerReviewAction action) noexcept
{
  return action != billing_api::RiskManagerReviewAction::Approved;
}

std::optional<std::uint64_t> getActorTgIdOfText(const std::string& text) noexcept
{
  std::uint64_t start = 0;
  while (start < text.size() && std::isspace(static_cast<std::uint8_t>(boxpp::charAt(text, start))) != 0)
  {
    ++start;
  }

  if (boxpp::charAt(text, start) == '+')
  {
    ++start;
  }

  // TODO(billing): review — changed from today: std::stoull accepts a '-' and wraps the number around
  // (a huge id); here a negative id is no id. Today: WithdrawalAPI.cpp:105-120.
  std::uint64_t end = start;
  while (end < text.size() && std::isdigit(static_cast<std::uint8_t>(boxpp::charAt(text, end))) != 0)
  {
    ++end;
  }

  if (end == start)
  {
    return std::nullopt;
  }

  const std::string_view digits       = boxpp::slice(text, start, end - start);
  std::uint64_t value                 = 0;
  const std::from_chars_result parsed = std::from_chars(digits.data(), digits.data() + digits.size(), value);
  if (parsed.ec != std::errc())
  {
    return std::nullopt;
  }

  return value;
}

std::optional<std::uint64_t> getTgManagerIdOfJson(const std::string& json) noexcept
{
  const nlohmann::json value = nlohmann::json::parse(json, nullptr, false);
  if (value.is_discarded())
  {
    return std::nullopt;
  }

  return getTgManagerId(value);
}

boxpp::ServiceResult<std::optional<ReviewComment>> parseManagerComment(const std::string& json, const std::string& operation) noexcept
{
  const nlohmann::json node = nlohmann::json::parse(json, nullptr, false);
  if (node.is_discarded())
  {
    return boxpp::ServiceResult<std::optional<ReviewComment>>::of(std::nullopt);
  }

  if (const std::string* text = node.get_ptr<const std::string*>())
  {
    const nlohmann::json entries =
      text->empty() ? nlohmann::json::array() : nlohmann::json::array({nlohmann::json::object({{"op", operation}, {"text", *text}})});

    return getComment(std::nullopt, *text, nlohmann::json::object({{"entries", entries}}));
  }

  if (!node.is_object())
  {
    return boxpp::ServiceResult<std::optional<ReviewComment>>::of(std::nullopt);
  }

  const nlohmann::json::const_iterator entries = node.find("entries");
  if (entries != node.end() && entries->is_array())
  {
    return getCommentOfEntries(*entries, operation);
  }

  const std::optional<std::string> textField = getTextField(node);
  if (!textField)
  {
    return notAString();
  }

  const std::optional<std::uint64_t> manager = node.contains("tg_manager_id") ? getTgManagerId(node.at("tg_manager_id")) : std::nullopt;
  if (textField->empty() && !manager)
  {
    return getComment(std::nullopt, std::string(), nlohmann::json::object({{"entries", nlohmann::json::array()}}));
  }

  nlohmann::json entry = nlohmann::json::object({{"op", operation}, {"text", *textField}});
  if (manager)
  {
    entry["tg_manager_id"] = *manager; // safe: `entry` is an object
  }

  return getComment(manager, *textField, nlohmann::json::object({{"entries", nlohmann::json::array({entry})}}));
}

std::string getReviewEnvelope(billing_api::RiskManagerReviewAction action, const ReviewComment& comment, const std::optional<std::uint64_t>& actorTgId) noexcept
{
  const nlohmann::json canonical = nlohmann::json::parse(comment.canonical(), nullptr, false);
  nlohmann::json payload         = canonical.is_object() ? canonical : nlohmann::json::object({{"entries", nlohmann::json::array()}});
  payload["stage"]               = "risk_manager_review";            // safe: `payload` is an object
  payload["action"]              = billing_api::toStringStd(action); // safe: `payload` is an object
  payload["source"]              = "support_bot";                    // safe: `payload` is an object
  payload["terminal"]            = true;                             // safe: `payload` is an object
  if (actorTgId)
  {
    payload["actor_tg_id"] = *actorTgId; // safe: `payload` is an object
  }

  const nlohmann::json::iterator entries = payload.find("entries");
  if (actorTgId && entries != payload.end() && entries->is_array())
  {
    for (nlohmann::json& entry : *entries)
    {
      if (entry.is_object() && !entry.contains("tg_manager_id"))
      {
        entry["tg_manager_id"] = *actorTgId; // safe: `entry` is an object
      }
    }
  }

  return getTextOf(payload);
}

} // namespace billing::withdrawals
