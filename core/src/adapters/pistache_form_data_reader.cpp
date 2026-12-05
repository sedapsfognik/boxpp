#include <boxpp/adapters/pistache/pistache_form_data_reader.hpp>

namespace boxpp
{

std::string_view PistacheFormDataReader::getMimeType() const
{
  return "multipart/form-data";
}

PistacheFormDataReader::PistacheFormDataReader(const std::map<std::string, std::string>& formData) : formData_(formData)
{
}

std::optional<std::string> PistacheFormDataReader::hasField(std::string_view fieldName) const noexcept
{
  if (formData_.find(std::string(fieldName)) != formData_.end())
  {
    return std::nullopt;
  }
  return "Field not found";
}

std::optional<std::string> PistacheFormDataReader::isNullField(std::string_view fieldName) const noexcept
{
  return "Form data fields cannot be null";
}

std::optional<std::string> PistacheFormDataReader::getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept
{
  auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }
  try
  {
    value = std::stoi(it->second);
    return std::nullopt;
  }
  catch (...)
  {
    return "Failed to parse field as int32";
  }
}

std::optional<std::string> PistacheFormDataReader::getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept
{
  std::optional<int32_t> tmp;
  auto err = getInt32Field(fieldName, tmp);
  if (err)
    return err;
  if (!tmp.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = static_cast<int8_t>(*tmp);
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept
{
  std::optional<int32_t> tmp;
  auto err = getInt32Field(fieldName, tmp);
  if (err)
    return err;
  if (!tmp.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = static_cast<int16_t>(*tmp);
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept
{
  auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }
  try
  {
    value = std::stoll(it->second);
    return std::nullopt;
  }
  catch (...)
  {
    return "Failed to parse field as int64";
  }
}

std::optional<std::string> PistacheFormDataReader::getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept
{
  std::optional<uint32_t> tmp;
  auto err = getUInt32Field(fieldName, tmp);
  if (err)
    return err;
  if (!tmp.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = static_cast<uint8_t>(*tmp);
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept
{
  std::optional<uint32_t> tmp;
  auto err = getUInt32Field(fieldName, tmp);
  if (err)
    return err;
  if (!tmp.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }
  value = static_cast<uint16_t>(*tmp);
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept
{
  auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }
  try
  {
    value = std::stoul(it->second);
    return std::nullopt;
  }
  catch (...)
  {
    return "Failed to parse field as uint32";
  }
}

std::optional<std::string> PistacheFormDataReader::getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept
{
  auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }
  try
  {
    value = std::stoull(it->second);
    return std::nullopt;
  }
  catch (...)
  {
    return "Failed to parse field as uint64";
  }
}

std::optional<std::string> PistacheFormDataReader::isStringField(std::string_view fieldName) const noexcept
{
  return hasField(fieldName);
}

std::optional<std::string> PistacheFormDataReader::getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }
  value = it->second;
  return std::nullopt;
}

std::optional<std::string> PistacheFormDataReader::isBoolField(std::string_view fieldName) const noexcept
{
  auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  std::string s = it->second;
  std::transform(s.begin(),
                 s.end(),
                 s.begin(),
                 [](unsigned char c)
                 {
                   return std::tolower(c);
                 });
  if (s == "true" || s == "1" || s == "false" || s == "0")
  {
    return std::nullopt;
  }
  return "Field '" + std::string(fieldName) + "' is not a boolean";
}

std::optional<std::string> PistacheFormDataReader::getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  std::optional<std::string> str;
  auto err = getStringField(fieldName, str);
  if (err)
    return err;
  if (!str.has_value())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  std::string s = *str;
  std::transform(s.begin(),
                 s.end(),
                 s.begin(),
                 [](unsigned char c)
                 {
                   return std::tolower(c);
                 });

  if (s == "true" || s == "1")
  {
    value = true;
    return std::nullopt;
  }
  else if (s == "false" || s == "0")
  {
    value = false;
    return std::nullopt;
  }
  return "Invalid boolean value";
}

std::optional<std::string> PistacheFormDataReader::getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept
{
  auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }
  try
  {
    value = std::stof(it->second);
    return std::nullopt;
  }
  catch (...)
  {
    return "Failed to parse field as float";
  }
}

std::optional<std::string> PistacheFormDataReader::getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept
{
  auto it = formData_.find(std::string(fieldName));
  if (it == formData_.end())
  {
    // Field missing: set nullopt, return no error
    value = std::nullopt;
    return std::nullopt;
  }
  try
  {
    value = std::stod(it->second);
    return std::nullopt;
  }
  catch (...)
  {
    return "Failed to parse field as double";
  }
}

std::optional<std::string> PistacheFormDataReader::isArrayField(std::string_view fieldName) const noexcept
{
  return "Form data does not support arrays";
}

std::optional<std::string> PistacheFormDataReader::getArrayFieldSize(std::string_view fieldName, size_t& size) const noexcept
{
  return "Form data does not support arrays";
}

std::unique_ptr<IDataReader> PistacheFormDataReader::getArrayFieldElement(std::string_view fieldName, size_t index) const noexcept
{
  return nullptr;
}

std::optional<std::string> PistacheFormDataReader::isNestedObjectField(std::string_view fieldName) const noexcept
{
  return "Form data does not support nested objects";
}

std::unique_ptr<IDataReader> PistacheFormDataReader::getNestedObjectField(std::string_view fieldName) const noexcept
{
  return nullptr;
}

std::optional<std::string> PistacheFormDataReader::getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept
{
  return getStringField(fieldName, value);
}

} // namespace boxpp
