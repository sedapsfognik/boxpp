#include "billing/providers/kvitum/KvitumForm.hpp"

#include "billing/transport/FormEncoding.hpp"

#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing::providers::kvitum
{

std::map<std::string, std::string> callbackFields(std::string_view body) noexcept
{
  // TODO(billing): today's uri::decode throws on a '%' without two hex digits (a 500); here it stays as it
  // is. Today: DepositAPI.cpp:1121.
  const std::string decoded = percentDecode(body, false);
  const std::string_view text(decoded);
  std::map<std::string, std::string> fields;
  std::uint64_t position = 0;
  bool more              = true;
  while (more)
  {
    const std::uint64_t ampersand = text.find('&', position);
    const std::uint64_t separator = ampersand != std::string_view::npos ? ampersand : text.find(';', position);
    const std::uint64_t end       = separator == std::string_view::npos ? text.size() : separator;
    const std::string_view pair   = boxpp::slice(text, position, end - position);
    const std::uint64_t equals    = pair.find('=');
    if (equals != std::string_view::npos)
    {
      fields.insert_or_assign(std::string(boxpp::slice(pair, 0, equals)), std::string(boxpp::slice(pair, equals + 1)));
    }
    more     = separator != std::string_view::npos;
    position = end + 1;
  }
  return fields;
}

} // namespace billing::providers::kvitum
