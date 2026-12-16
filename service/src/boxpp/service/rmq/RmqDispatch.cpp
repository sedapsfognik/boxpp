#include <optional>
#include <string>

#include <boxpp/service/rmq/RmqDispatch.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

RmqDiscriminator rmqDiscriminator(const std::string& body, const std::string& field) noexcept
{
  const nlohmann::json message = nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false);
  if (message.is_discarded() || !message.is_object())
  {
    return {std::nullopt, "the body is not a JSON object"};
  }

  const auto value = message.find(field);
  if (value == message.end())
  {
    return {std::nullopt, "'" + field + "' is missing — it tells the queue's messages apart"};
  }

  if (!value->is_number_integer() && !value->is_string())
  {
    return {std::nullopt, "'" + field + "' must be an integer or a string"};
  }

  return {value->dump(), {}};
}

} // namespace boxpp
