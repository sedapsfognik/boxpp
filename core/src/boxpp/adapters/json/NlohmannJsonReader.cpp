#include <algorithm>
#include <limits>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/detail/ArrayElementFieldName.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

namespace
{

#ifdef BOXPP_USE_NLOHMANNJSON_ADAPTER
// Registers the nlohmann JSON reader for application/json MIME type during static initialisation.
bool registerNlohmannReader() noexcept
{
  AdapterRegistry::instance().registerStringReader("application/json",
                                                   [](const std::string& data)
                                                   {
                                                     return std::make_unique<NlohmannJsonReader>(data);
                                                   });

  return true;
}

[[maybe_unused]] const bool nlohmannReaderRegistered = registerNlohmannReader();
#endif

template<typename T>
std::optional<std::string> narrowSigned(const int64_t raw, std::optional<T>& out) noexcept
{
  if (raw < static_cast<int64_t>(std::numeric_limits<T>::min()) || raw > static_cast<int64_t>(std::numeric_limits<T>::max()))
  {
    return "Value out of range for target type";
  }

  out = static_cast<T>(raw);
  return std::nullopt;
}

template<typename T>
std::optional<std::string> narrowUnsigned(const uint64_t raw, std::optional<T>& out) noexcept
{
  if (raw > static_cast<uint64_t>(std::numeric_limits<T>::max()))
  {
    return "Value out of range for target type";
  }

  out = static_cast<T>(raw);
  return std::nullopt;
}

} // namespace

std::string_view NlohmannJsonReader::getMimeType() const noexcept
{
  return "application/json";
}

// Defined here, where nlohmann::json is complete.
NlohmannJsonReader::~NlohmannJsonReader() noexcept = default;

NlohmannJsonReader::NlohmannJsonReader(const nlohmann::json& json) noexcept
  : document_(std::make_unique<nlohmann::json>(json))
  , json_(*document_)
  , parsed_{true}
  , parseOk_{true}
  , parseError_{}
  , raw_{}
{
}

NlohmannJsonReader::NlohmannJsonReader(const std::string& jsonText) noexcept
  : document_(std::make_unique<nlohmann::json>())
  , json_(*document_)
  , parsed_{false}
  , parseOk_{true}
  , parseError_{}
  , raw_(jsonText)
{
}

std::optional<std::string> NlohmannJsonReader::hasField(const std::string_view fieldName) const noexcept
{
  if (!parsed_)
  {
    // Use non-throwing parse so callers don't need to manage exceptions.
    json_ = nlohmann::json::parse(raw_,
                                  nullptr,
                                  /*allow_exceptions=*/false,
                                  /*ignore_comments=*/true);

    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  if (!json_.contains(std::string(fieldName)))
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  return std::nullopt;
}

const nlohmann::json* NlohmannJsonReader::findField(const std::string_view fieldName) const noexcept
{
  if (!json_.is_object())
  {
    return nullptr;
  }

  const auto it = json_.find(std::string(fieldName));
  return it == json_.end() ? nullptr : &*it;
}

std::optional<std::string> NlohmannJsonReader::isNullField(const std::string_view fieldName) const noexcept
{
  if (!parsed_)
  {
    // Use non-throwing parse so callers don't need to manage exceptions.
    json_ = nlohmann::json::parse(raw_,
                                  nullptr,
                                  /*allow_exceptions=*/false,
                                  /*ignore_comments=*/true);

    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const nlohmann::json& field = *found;
  if (!field.is_null())
  {
    return "Field '" + std::string(fieldName) + "' is not null";
  }

  return std::nullopt;
}

std::optional<std::string> NlohmannJsonReader::getInt8Field(const std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  std::optional<int64_t> raw;
  if (const std::optional<std::string> error = getInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowSigned(*raw, value);
}

std::optional<std::string> NlohmannJsonReader::getInt16Field(const std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  std::optional<int64_t> raw;
  if (const std::optional<std::string> error = getInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowSigned(*raw, value);
}

std::optional<std::string> NlohmannJsonReader::getInt32Field(const std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  std::optional<int64_t> raw;
  if (const std::optional<std::string> error = getInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowSigned(*raw, value);
}

std::optional<std::string> NlohmannJsonReader::getInt64Field(const std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  // Field missing: set nullopt, return no error
  if (!json_.contains(std::string(fieldName)))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const nlohmann::json& field = *found;
  if (field.is_number_integer())
  {
    value = json_.value(std::string(fieldName), int64_t{});
    return std::nullopt;
  }

  if (field.is_number_unsigned())
  {
    const uint64_t raw = json_.value(std::string(fieldName), uint64_t{});
    if (raw > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
    {
      return "Field '" + std::string(fieldName) + "' value too large for int64";
    }

    value = static_cast<int64_t>(raw);
    return std::nullopt;
  }

  return "Field '" + std::string(fieldName) + "' is not an integer";
}

std::optional<std::string> NlohmannJsonReader::getUInt8Field(const std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  std::optional<uint64_t> raw;
  if (const std::optional<std::string> error = getUInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowUnsigned(*raw, value);
}

std::optional<std::string> NlohmannJsonReader::getUInt16Field(const std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  std::optional<uint64_t> raw;
  if (const std::optional<std::string> error = getUInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowUnsigned(*raw, value);
}

std::optional<std::string> NlohmannJsonReader::getUInt32Field(const std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  std::optional<uint64_t> raw;
  if (const std::optional<std::string> error = getUInt64Field(fieldName, raw))
  {
    return error;
  }

  if (!raw.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  return narrowUnsigned(*raw, value);
}

std::optional<std::string> NlohmannJsonReader::getUInt64Field(const std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  // Field missing: set nullopt, return no error
  if (!json_.contains(std::string(fieldName)))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const nlohmann::json& field = *found;
  if (field.is_number_unsigned())
  {
    value = json_.value(std::string(fieldName), uint64_t{});
    return std::nullopt;
  }

  if (field.is_number_integer())
  {
    const int64_t raw = json_.value(std::string(fieldName), int64_t{});
    if (raw < 0)
    {
      return "Field '" + std::string(fieldName) + "' has negative value, cannot convert to unsigned";
    }

    value = static_cast<uint64_t>(raw);
    return std::nullopt;
  }

  return "Field '" + std::string(fieldName) + "' is not an unsigned integer";
}

std::optional<std::string> NlohmannJsonReader::isStringField(const std::string_view fieldName) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr || !found->is_string())
  {
    return "Field '" + std::string(fieldName) + "' is not a string";
  }

  return std::nullopt;
}

std::optional<std::string> NlohmannJsonReader::getStringField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  // Field missing: set nullopt, return no error
  if (!json_.contains(std::string(fieldName)))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const nlohmann::json& field = *found;
  if (!field.is_string())
  {
    return "Field '" + std::string(fieldName) + "' is not a string";
  }

  value = json_.value(std::string(fieldName), std::string{});
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonReader::isBoolField(const std::string_view fieldName) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr || !found->is_boolean())
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean";
  }

  return std::nullopt;
}

std::optional<std::string> NlohmannJsonReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  // Field missing: set nullopt, return no error
  if (!json_.contains(std::string(fieldName)))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const nlohmann::json& field = *found;
  if (!field.is_boolean())
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean";
  }

  value = json_.value(std::string(fieldName), bool{});
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonReader::getF64Field(const std::string_view fieldName, std::optional<double>& value) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  // Field missing: set nullopt, return no error
  if (!json_.contains(std::string(fieldName)))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const nlohmann::json& field = *found;
  if (!field.is_number())
  {
    return "Field '" + std::string(fieldName) + "' is not a number";
  }

  if (field.is_number_float())
  {
    value = json_.value(std::string(fieldName), double{});
    return std::nullopt;
  }

  if (field.is_number_integer())
  {
    value = static_cast<double>(json_.value(std::string(fieldName), int64_t{}));
    return std::nullopt;
  }

  if (field.is_number_unsigned())
  {
    value = static_cast<double>(json_.value(std::string(fieldName), uint64_t{}));
    return std::nullopt;
  }

  return "Field '" + std::string(fieldName) + "' failed to extract numeric value";
}

std::optional<std::string> NlohmannJsonReader::getF32Field(const std::string_view fieldName, std::optional<float>& value) const noexcept
{
  std::optional<double> asDouble;
  if (const std::optional<std::string> error = getF64Field(fieldName, asDouble))
  {
    return error;
  }

  if (!asDouble.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  if (*asDouble < -static_cast<double>(std::numeric_limits<float>::max()) || *asDouble > static_cast<double>(std::numeric_limits<float>::max()))
  {
    return "Field '" + std::string(fieldName) + "' value out of range for float";
  }

  value = static_cast<float>(*asDouble);
  return std::nullopt;
}

std::optional<std::string> NlohmannJsonReader::isArrayField(const std::string_view fieldName) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr || !found->is_array())
  {
    return "Field '" + std::string(fieldName) + "' is not an array";
  }

  return std::nullopt;
}

std::optional<std::string> NlohmannJsonReader::isNestedObjectField(const std::string_view fieldName) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr || !found->is_object())
  {
    return "Field '" + std::string(fieldName) + "' is not an object";
  }

  return std::nullopt;
}

std::optional<std::string> NlohmannJsonReader::getArrayFieldSize(const std::string_view fieldName, std::uint64_t& size) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  if (const std::optional<std::string> error = hasField(fieldName))
  {
    return error;
  }

  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const nlohmann::json& field = *found;
  if (!field.is_array())
  {
    return "Field '" + std::string(fieldName) + "' is not an array";
  }

  size = field.size();
  return std::nullopt;
}

std::unique_ptr<DataReader> NlohmannJsonReader::getArrayFieldElement(const std::string_view fieldName, const std::uint64_t index) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return nullptr;
  }

  const auto it = json_.find(std::string(fieldName));
  if (it == json_.end() || !it->is_array())
  {
    return nullptr;
  }

  if (index >= it->size())
  {
    return nullptr;
  }

  const nlohmann::json* const elemPtr = elementAt(*it, index);
  if (elemPtr == nullptr)
  {
    return nullptr;
  }

  const nlohmann::json& elem = *elemPtr;

  // For object or array elements, return a reader over the element itself so
  // object and nested validations see the natural JSON structure. For scalar
  // elements, wrap them under a fixed pseudo-field name so scalar field
  // validators (which expect a named field) can continue to work via
  // detail::arrayElementFieldName().
  if (elem.is_object() || elem.is_array())
  {
    return std::make_unique<NlohmannJsonReader>(elem);
  }

  const nlohmann::json wrapper = nlohmann::json::object({{detail::arrayElementFieldName(), elem}});
  return std::make_unique<NlohmannJsonReader>(wrapper);
}

std::unique_ptr<DataReader> NlohmannJsonReader::getNestedObjectField(const std::string_view fieldName) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return nullptr;
  }

  const auto it = json_.find(std::string(fieldName));
  if (it == json_.end() || !it->is_object())
  {
    return nullptr;
  }

  return std::make_unique<NlohmannJsonReader>(*it);
}

std::optional<std::string> NlohmannJsonReader::getRawJsonField(const std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  if (!parsed_)
  {
    json_ = nlohmann::json::parse(raw_, nullptr, false, true);
    if (json_.is_discarded())
    {
      parseOk_    = false;
      parseError_ = "Invalid JSON payload: " + raw_;
      json_       = nlohmann::json::object();
    }
    else
    {
      parseOk_ = true;
      parseError_.clear();
    }

    parsed_ = true;
  }

  if (!parseOk_)
  {
    return parseError_;
  }

  if (!json_.contains(std::string(fieldName)))
  {
    value = std::nullopt;
    return std::nullopt;
  }

  // For string nodes the content IS the JSON payload (the user supplied a
  // serialized JSON string). For all other node types (array, object, number,
  // bool) dump() the node itself to produce the JSON text.
  const nlohmann::json* const found = findField(fieldName);
  if (found == nullptr)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  const nlohmann::json& node = *found;
  if (node.is_string())
  {
    value = node.get<std::string>();
  }
  else
  {
    value = node.dump();
  }

  return std::nullopt;
}

std::optional<std::string> NlohmannJsonReader::unknownField(const std::vector<std::string_view>& known) const noexcept
{
  if (!parsed_ || !parseOk_ || !json_.is_object())
  {
    return std::nullopt;
  }

  for (const auto& item : json_.items())
  {
    if (std::find(known.begin(), known.end(), std::string_view(item.key())) == known.end())
    {
      return item.key();
    }
  }

  return std::nullopt;
}

} // namespace boxpp
