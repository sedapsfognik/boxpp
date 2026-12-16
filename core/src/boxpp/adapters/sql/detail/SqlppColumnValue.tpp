#pragma once

#include <variant>

namespace boxpp::detail
{

template<typename Clock, typename Duration>
bool columnValue(const SqlppRowWriterBase::FieldValue& field, std::optional<std::chrono::time_point<Clock, Duration>>& value) noexcept
{
  if (const int64_t* const milliseconds = std::get_if<int64_t>(&field))
  {
    value = std::chrono::time_point<Clock, Duration>(std::chrono::floor<Duration>(std::chrono::milliseconds(*milliseconds)));
  }

  return true;
}

template<typename Other>
bool columnValue(const SqlppRowWriterBase::FieldValue& /*field*/, std::optional<Other>& /*value*/) noexcept
{
  return true;
}

} // namespace boxpp::detail
