#include <charconv>
#include <cstdint>

#include <boxpp/adapters/detail/NumberText.hpp>

#include <system_error>

namespace boxpp::detail
{

template<typename T>
std::optional<T> numberFromText(const std::string_view text) noexcept
{
  T value{};
  const char* const end             = text.data() + text.size();
  const std::from_chars_result read = std::from_chars(text.data(), end, value);
  if (text.empty() || read.ec != std::errc() || read.ptr != end)
  {
    return std::nullopt;
  }

  return value;
}

template std::optional<std::int8_t> numberFromText<std::int8_t>(std::string_view text) noexcept;
template std::optional<std::int16_t> numberFromText<std::int16_t>(std::string_view text) noexcept;
template std::optional<std::int32_t> numberFromText<std::int32_t>(std::string_view text) noexcept;
template std::optional<std::int64_t> numberFromText<std::int64_t>(std::string_view text) noexcept;
template std::optional<std::uint8_t> numberFromText<std::uint8_t>(std::string_view text) noexcept;
template std::optional<std::uint16_t> numberFromText<std::uint16_t>(std::string_view text) noexcept;
template std::optional<std::uint32_t> numberFromText<std::uint32_t>(std::string_view text) noexcept;
template std::optional<std::uint64_t> numberFromText<std::uint64_t>(std::string_view text) noexcept;
template std::optional<float> numberFromText<float>(std::string_view text) noexcept;
template std::optional<double> numberFromText<double>(std::string_view text) noexcept;

} // namespace boxpp::detail
