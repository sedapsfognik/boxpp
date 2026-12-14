#include "billing/providers/monofop/MonoFopDestination.hpp"

#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing::providers::monofop
{

std::string transactionUuidText(std::string_view destination) noexcept
{
  const std::uint64_t space = destination.rfind(' ');
  return space == std::string_view::npos ? std::string(destination) : std::string(boxpp::slice(destination, space + 1));
}

} // namespace billing::providers::monofop
