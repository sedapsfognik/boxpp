#include <algorithm>
#include <cctype>
#include <cstdint>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/chron/detail/CronText.hpp>

#include <string_view>

namespace boxpp::detail
{

namespace
{

bool isSpace(const char character) noexcept
{
  return std::isspace(static_cast<unsigned char>(character)) != 0;
}

} // namespace

std::string_view trimmedCronText(const std::string_view text) noexcept
{
  std::uint64_t begin = 0;
  std::uint64_t end   = text.size();
  while (begin < end && isSpace(charAt(text, begin)))
  {
    ++begin;
  }

  while (end > begin && isSpace(charAt(text, end - 1)))
  {
    --end;
  }

  return slice(text, begin, end - begin);
}

std::vector<std::string_view> splitCronText(const std::string_view text, const char separator) noexcept
{
  std::vector<std::string_view> parts;
  std::uint64_t start = 0;
  while (true)
  {
    const std::uint64_t end = std::min<std::uint64_t>(text.find(separator, start), text.size()); // npos -> the end
    parts.push_back(trimmedCronText(slice(text, start, end - start)));
    if (end >= text.size())
    {
      return parts;
    }

    start = end + 1;
  }
}

} // namespace boxpp::detail
