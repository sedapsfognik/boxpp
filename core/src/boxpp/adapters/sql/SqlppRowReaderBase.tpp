#pragma once

namespace boxpp::detail
{

template<typename Row>
SqlppRowReaderBase::SqlppRowReaderBase(const Row& row) noexcept
{
  row._apply(
    [this](const auto& field)
    {
      storeField(field);
    });
}

template<typename Field>
void SqlppRowReaderBase::storeField(const Field& field) noexcept
{
  if (field.is_null())
  {
    return;
  }

  storeValue(std::string(Field::_alias_t::_literal), field.value());
}

template<typename Clock, typename Duration>
void SqlppRowReaderBase::storeValue(const std::string& name, const std::chrono::time_point<Clock, Duration>& value) noexcept
{
  const std::chrono::milliseconds sinceEpoch = std::chrono::floor<std::chrono::milliseconds>(value.time_since_epoch());
  storeValue(name, static_cast<int64_t>(sinceEpoch.count()));
}

template<typename Rep, typename Period>
void SqlppRowReaderBase::storeValue(const std::string& name, const std::chrono::duration<Rep, Period>& value) noexcept
{
  const std::chrono::milliseconds milliseconds = std::chrono::floor<std::chrono::milliseconds>(value);
  storeValue(name, static_cast<int64_t>(milliseconds.count()));
}

template<typename Other>
void SqlppRowReaderBase::storeValue(const std::string& /*name*/, const Other& /*value*/) noexcept
{
}

} // namespace boxpp::detail
