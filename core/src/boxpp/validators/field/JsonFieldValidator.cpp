#include <exception>

#include <boxpp/validators/field/JsonFieldValidator.hpp>

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
#include <rapidjson/document.h>
#elif defined(BOXPP_USE_NLOHMANNJSON_ADAPTER)
#include <nlohmann/json.hpp>
#endif

namespace boxpp
{

JsonFieldValidator::JsonFieldValidator(const std::string& fieldName, const bool isOptional, const bool isNullable) noexcept
  : FieldValidatorBase(fieldName, isOptional, isNullable)
{
}

std::optional<std::string> JsonFieldValidator::validate(const DataReader& adapter) const noexcept
{
  const std::string& fieldName = getFieldName();

  // First check if field is present
  if (const std::optional<std::string> error = adapter.hasField(fieldName))
  {
    // Field missing
    if (isOptional())
    {
      return std::nullopt;
    }

    return "Field '" + fieldName + "' is missing from JSON object";
  }

  // Check if field is null (must check before getting value)
  if (const std::optional<std::string> notNullError = adapter.isNullField(fieldName); !notNullError)
  {
    // Field is null
    if (isNullable())
    {
      return std::nullopt;
    }

    return "Field '" + fieldName + "' cannot be null";
  }

  // Field is present and not null, get the raw JSON representation
  std::optional<std::string> raw;
  if (const std::optional<std::string> error = adapter.getRawJsonField(fieldName, raw))
  {
    return "Field '" + fieldName + "' could not be read as JSON: " + *error;
  }

  // Value should be present since field exists and is not null
  if (!raw.has_value())
  {
    return "Field '" + fieldName + "' could not be read";
  }

  const std::string& v = *raw;

  // Treat empty string as invalid JSON payload.
  if (v.empty())
  {
    return "Field '" + fieldName + "' contains empty JSON string";
  }

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
  rapidjson::Document doc;
  doc.Parse(v.c_str());
  if (doc.HasParseError())
  {
    return "Field '" + fieldName + "' contains invalid JSON payload";
  }
#elif defined(BOXPP_USE_NLOHMANNJSON_ADAPTER)
  const nlohmann::json parsed = nlohmann::json::parse(v,
                                                      nullptr,
                                                      /*allow_exceptions=*/false,
                                                      /*ignore_comments=*/true);

  if (parsed.is_discarded())
  {
    return "Field '" + fieldName + "' contains invalid JSON payload";
  }
#endif

  return std::nullopt;
}

} // namespace boxpp

namespace boxpp
{

std::optional<std::string> JsonFieldValidator::validateValue(const std::string& value) const noexcept
{
  if (value.empty())
  {
    if (isOptional())
    {
      return std::nullopt;
    }

    return "Field '" + getFieldName() + "' contains empty JSON string";
  }

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
  rapidjson::Document doc;
  doc.Parse(value.c_str());
  if (doc.HasParseError())
  {
    return "Field '" + getFieldName() + "' contains invalid JSON payload";
  }
#elif defined(BOXPP_USE_NLOHMANNJSON_ADAPTER)
  const nlohmann::json parsed = nlohmann::json::parse(value, nullptr, false, true);
  if (parsed.is_discarded())
  {
    return "Field '" + getFieldName() + "' contains invalid JSON payload";
  }
#endif
  return std::nullopt;
}

} // namespace boxpp
