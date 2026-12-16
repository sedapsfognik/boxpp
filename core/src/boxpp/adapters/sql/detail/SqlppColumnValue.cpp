#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/adapters/sql/detail/SqlppColumnValue.hpp>

namespace boxpp::detail
{

bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<int64_t>& value) noexcept
{
  if (const int64_t* const number = std::get_if<int64_t>(&field))
  {
    value = *number;
  }
  else if (const uint64_t* const unsignedNumber = std::get_if<uint64_t>(&field))
  {
    value = static_cast<int64_t>(*unsignedNumber);
  }
  else if (const double* const realNumber = std::get_if<double>(&field))
  {
    value = static_cast<int64_t>(*realNumber);
  }
  else if (const bool* const flag = std::get_if<bool>(&field))
  {
    value = static_cast<int64_t>(*flag ? 1 : 0);
  }
  else if (const std::string* const text = std::get_if<std::string>(&field))
  {
    value = numberFromText<int64_t>(*text);
    return value.has_value();
  }

  return true;
}

bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<uint64_t>& value) noexcept
{
  if (const uint64_t* const number = std::get_if<uint64_t>(&field))
  {
    value = *number;
  }
  else if (const int64_t* const signedNumber = std::get_if<int64_t>(&field))
  {
    value = static_cast<uint64_t>(*signedNumber);
  }
  else if (const double* const realNumber = std::get_if<double>(&field))
  {
    value = static_cast<uint64_t>(*realNumber);
  }
  else if (const bool* const flag = std::get_if<bool>(&field))
  {
    value = static_cast<uint64_t>(*flag ? 1 : 0);
  }
  else if (const std::string* const text = std::get_if<std::string>(&field))
  {
    value = numberFromText<uint64_t>(*text);
    return value.has_value();
  }

  return true;
}

bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<double>& value) noexcept
{
  if (const double* const number = std::get_if<double>(&field))
  {
    value = *number;
  }
  else if (const int64_t* const signedNumber = std::get_if<int64_t>(&field))
  {
    value = static_cast<double>(*signedNumber);
  }
  else if (const uint64_t* const unsignedNumber = std::get_if<uint64_t>(&field))
  {
    value = static_cast<double>(*unsignedNumber);
  }
  else if (const bool* const flag = std::get_if<bool>(&field))
  {
    value = *flag ? 1.0 : 0.0;
  }
  else if (const std::string* const text = std::get_if<std::string>(&field))
  {
    value = numberFromText<double>(*text);
    return value.has_value();
  }

  return true;
}

bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<std::string>& value) noexcept
{
  if (const std::string* const text = std::get_if<std::string>(&field))
  {
    value = *text;
  }
  else if (const int64_t* const signedNumber = std::get_if<int64_t>(&field))
  {
    value = std::to_string(*signedNumber);
  }
  else if (const uint64_t* const unsignedNumber = std::get_if<uint64_t>(&field))
  {
    value = std::to_string(*unsignedNumber);
  }
  else if (const double* const realNumber = std::get_if<double>(&field))
  {
    value = std::to_string(*realNumber);
  }
  else if (const bool* const flag = std::get_if<bool>(&field))
  {
    value = std::string(*flag ? "1" : "0");
  }

  return true;
}

bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<bool>& value) noexcept
{
  if (const bool* const flag = std::get_if<bool>(&field))
  {
    value = *flag;
  }
  else if (const int64_t* const signedNumber = std::get_if<int64_t>(&field))
  {
    value = *signedNumber != 0;
  }
  else if (const uint64_t* const unsignedNumber = std::get_if<uint64_t>(&field))
  {
    value = *unsignedNumber != 0;
  }
  else if (const double* const realNumber = std::get_if<double>(&field))
  {
    value = *realNumber != 0.0;
  }
  else if (const std::string* const text = std::get_if<std::string>(&field))
  {
    value = !text->empty() && *text != "0" && *text != "false";
  }

  return true;
}

} // namespace boxpp::detail
