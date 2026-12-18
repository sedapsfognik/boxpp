#include "psps/monofop/MonoFopDestination.hpp"

#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing::psps::monofop
{

std::string getTransactionUuidText(std::string_view destination) noexcept
{
  const std::uint64_t space = destination.rfind(' ');
  return space == std::string_view::npos ? std::string(destination) : std::string(boxpp::slice(destination, space + 1));
}

} // namespace billing::psps::monofop
