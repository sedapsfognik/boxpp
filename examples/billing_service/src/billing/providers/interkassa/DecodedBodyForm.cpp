#include "billing/providers/interkassa/DecodedBodyForm.hpp"

#include "billing/transport/FormEncoding.hpp"

#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing::providers::interkassa
{

std::map<std::string, std::string> decodedBodyForm(std::string_view body) noexcept
{
  const std::string decoded = billing::percentDecode(body, false);
  const std::string_view query(decoded);
  std::map<std::string, std::string> fields;
  std::uint64_t start = 0;
  bool more           = true;
  while (more)
  {
    const std::uint64_t ampersand = query.find('&', start);
    const std::uint64_t end       = ampersand != std::string_view::npos ? ampersand : query.find(';', start);
    const std::string_view pair   = end == std::string_view::npos ? boxpp::slice(query, start, query.size() - start) : boxpp::slice(query, start, end - start);
    more                          = end != std::string_view::npos;
    start                         = more ? end + 1 : query.size();
    const std::uint64_t equals    = pair.find('=');
    if (equals == std::string_view::npos)
    {
      continue;
    }
    fields.insert_or_assign(std::string(boxpp::slice(pair, 0, equals)), std::string(boxpp::slice(pair, equals + 1, pair.size() - equals - 1)));
  }
  return fields;
}

} // namespace billing::providers::interkassa
