#include "support/LoadSettings.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <sstream>

namespace ledger::test
{

namespace
{

std::string environmentOr(const char* name, const std::string& fallback) noexcept
{
  const char* value = std::getenv(name);
  return value ? std::string(value) : fallback;
}

} // namespace

bool loadTestsEnabled() noexcept
{
  return environmentOr("LEDGER_LOAD_TEST", "") == "1";
}

std::uint32_t loadSeconds() noexcept
{
  const std::string text  = environmentOr("LEDGER_LOAD_SECONDS", "10");
  std::uint32_t seconds   = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), seconds);
  return error == std::errc() && end == text.data() + text.size() && seconds > 0 ? seconds : 10;
}

std::vector<std::uint32_t> threadCounts() noexcept
{
  std::vector<std::uint32_t> counts;
  std::stringstream items(environmentOr("LEDGER_LOAD_THREADS", "1,4,16,32,64"));
  std::string item;
  while (std::getline(items, item, ','))
  {
    std::uint32_t count     = 0;
    const auto [end, error] = std::from_chars(item.data(), item.data() + item.size(), count);
    if (error == std::errc() && end == item.data() + item.size() && count > 0)
    {
      counts.push_back(count);
    }
  }
  return counts;
}

std::uint32_t mostThreads() noexcept
{
  const std::vector<std::uint32_t> counts = threadCounts();
  return counts.empty() ? 1 : *std::max_element(counts.begin(), counts.end());
}

std::optional<std::string> httpLoadUrl() noexcept
{
  const std::string url = environmentOr("LEDGER_LOAD_HTTP_URL", "");
  return url.empty() ? std::nullopt : std::optional<std::string>(url);
}

std::string httpLoadApiKey() noexcept
{
  return environmentOr("LEDGER_LOAD_HTTP_API_KEY", "");
}

} // namespace ledger::test
