#include "billing/providers/insideex/InsideExCardMask.hpp"

#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing::providers::insideex
{

std::string maskedPocketAddress(const std::string& pocketAddress) noexcept
{
  const std::uint64_t size = pocketAddress.size();
  if (size < 10)
  {
    return std::string(size, '*');
  }
  return std::string(boxpp::slice(pocketAddress, 0, 6)) + "+" + std::string(boxpp::slice(pocketAddress, size - 4, 4));
}

} // namespace billing::providers::insideex
