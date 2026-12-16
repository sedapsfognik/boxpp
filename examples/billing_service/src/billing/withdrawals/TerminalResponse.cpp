#include "billing/withdrawals/TerminalResponse.hpp"

#include <cctype>
#include <cstdint>

#include <nlohmann/json.hpp>

namespace billing::withdrawals
{

namespace
{

std::string lowerCase(const std::string& text) noexcept
{
  std::string lowered;
  for (const char character : text)
  {
    lowered.push_back(static_cast<char>(std::tolower(static_cast<std::uint8_t>(character))));
  }

  return lowered;
}

// TransactionResponseUtils.cpp:12-50: the object's own `terminal` flag.
bool readTerminalFlag(const nlohmann::json& value) noexcept
{
  if (!value.is_object())
  {
    return false;
  }

  const nlohmann::json::const_iterator terminal = value.find("terminal");
  if (terminal == value.end())
  {
    return false;
  }

  if (const bool* flag = terminal->get_ptr<const bool*>())
  {
    return *flag;
  }

  if (const std::int64_t* number = terminal->get_ptr<const std::int64_t*>())
  {
    return *number != 0;
  }

  if (const std::uint64_t* number = terminal->get_ptr<const std::uint64_t*>())
  {
    return *number != 0;
  }

  if (const std::string* text = terminal->get_ptr<const std::string*>())
  {
    const std::string lowered = lowerCase(*text);
    return lowered == "true" || lowered == "1";
  }

  return false;
}

// TransactionResponseUtils.cpp:52-79: a one-element array is unwrapped, a JSON string parsed again
// while depth < 2.
bool readTerminalFlagRecursive(const nlohmann::json& value, std::uint8_t depth) noexcept
{
  if (value.is_array())
  {
    if (value.size() != 1)
    {
      return false;
    }

    // TODO(billing): today a one-element array nests without a depth limit (bounded only by the JSON
    // parser's nesting); kept.
    return readTerminalFlagRecursive(value.at(0), static_cast<std::uint8_t>(depth + 1));
  }

  if (value.is_object())
  {
    return readTerminalFlag(value);
  }

  if (const std::string* text = value.get_ptr<const std::string*>())
  {
    if (depth >= 2)
    {
      return false;
    }

    const nlohmann::json nested = nlohmann::json::parse(*text, nullptr, false);
    if (!nested.is_discarded())
    {
      return readTerminalFlagRecursive(nested, static_cast<std::uint8_t>(depth + 1));
    }
  }

  return false;
}

} // namespace

bool isTerminalRiskResponse(const std::optional<std::string>& raw) noexcept
{
  if (!raw || raw->empty())
  {
    return false;
  }

  const nlohmann::json value = nlohmann::json::parse(*raw, nullptr, false);
  if (value.is_discarded())
  {
    return false;
  }

  // Some legacy write paths store the JSON as an already-serialised string value.
  return readTerminalFlagRecursive(value, 0);
}

} // namespace billing::withdrawals
