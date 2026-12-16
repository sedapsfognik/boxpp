#include <limits>

#include <boxpp/adapters/detail/FieldTextNumber.hpp>
#include <boxpp/adapters/detail/NumberText.hpp>

namespace boxpp::detail
{

namespace
{

// A signed integer of type T: read as an int64_t, then checked against T's range.
template<typename T>
std::optional<std::string> signedFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<T>& value) noexcept
{
  const std::optional<int64_t> number = numberFromText<int64_t>(text);
  if (!number)
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as integer: '" + text + "'";
  }

  if (*number < static_cast<int64_t>(std::numeric_limits<T>::min()) || *number > static_cast<int64_t>(std::numeric_limits<T>::max()))
  {
    return "Field '" + std::string(fieldName) + "' value out of range";
  }

  value = static_cast<T>(*number);
  return std::nullopt;
}

// An unsigned integer of type T: read as a uint64_t, then checked against T's range.
template<typename T>
std::optional<std::string> unsignedFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<T>& value) noexcept
{
  const std::optional<uint64_t> number = numberFromText<uint64_t>(text);
  if (!number)
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as unsigned integer: '" + text + "'";
  }

  if (*number > static_cast<uint64_t>(std::numeric_limits<T>::max()))
  {
    return "Field '" + std::string(fieldName) + "' value out of range";
  }

  value = static_cast<T>(*number);
  return std::nullopt;
}

} // namespace

std::optional<std::string> numberFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<int8_t>& value) noexcept
{
  return signedFromFieldText(fieldName, text, value);
}

std::optional<std::string> numberFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<int16_t>& value) noexcept
{
  return signedFromFieldText(fieldName, text, value);
}

std::optional<std::string> numberFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<int32_t>& value) noexcept
{
  return signedFromFieldText(fieldName, text, value);
}

std::optional<std::string> numberFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<int64_t>& value) noexcept
{
  return signedFromFieldText(fieldName, text, value);
}

std::optional<std::string> numberFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<uint8_t>& value) noexcept
{
  return unsignedFromFieldText(fieldName, text, value);
}

std::optional<std::string> numberFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<uint16_t>& value) noexcept
{
  return unsignedFromFieldText(fieldName, text, value);
}

std::optional<std::string> numberFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<uint32_t>& value) noexcept
{
  return unsignedFromFieldText(fieldName, text, value);
}

std::optional<std::string> numberFromFieldText(const std::string_view fieldName, const std::string& text, std::optional<uint64_t>& value) noexcept
{
  return unsignedFromFieldText(fieldName, text, value);
}

std::optional<std::string> numberFromFieldText(const std::string_view fieldName, const std::string& text, double& value) noexcept
{
  const std::optional<double> number = numberFromText<double>(text);
  if (!number)
  {
    return "Field '" + std::string(fieldName) + "' cannot be parsed as float: '" + text + "'";
  }

  value = *number;
  return std::nullopt;
}

} // namespace boxpp::detail
