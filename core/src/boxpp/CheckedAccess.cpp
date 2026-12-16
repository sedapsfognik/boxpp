#include <boxpp/CheckedAccess.hpp>

namespace boxpp
{

char charAt(const std::string_view text, const std::uint64_t index) noexcept
{
  const char* const character = elementAt(text, index);
  return character == nullptr ? '\0' : *character;
}

std::string_view slice(const std::string_view text, const std::uint64_t position, const std::uint64_t length) noexcept
{
  const std::uint64_t size = static_cast<std::uint64_t>(text.size());
  if (position >= size)
  {
    return {};
  }

  const std::uint64_t available = size - position;
  const std::uint64_t taken     = length < available ? length : available;
  return std::string_view(text.data() + position, static_cast<std::string_view::size_type>(taken));
}

} // namespace boxpp
