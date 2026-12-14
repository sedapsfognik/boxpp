#include "ledger/core/Fnv1a.hpp"

#include <boxpp/CheckedAccess.hpp>

#include <string_view>

namespace ledger
{

void Fnv1a::addByte(const std::uint8_t byte) noexcept
{
  hash_ ^= byte;
  hash_ *= 1099511628211ULL;
}

void Fnv1a::addNumber(const std::uint64_t number) noexcept
{
  for (std::uint32_t shift = 0; shift < 64; shift += 8)
  {
    addByte(static_cast<std::uint8_t>((number >> shift) & 0xFF));
  }
}

void Fnv1a::addText(const std::string& text) noexcept
{
  addNumber(text.size());
  for (const char character : text)
  {
    addByte(static_cast<std::uint8_t>(character));
  }
}

void Fnv1a::addOptionalText(const std::optional<std::string>& text) noexcept
{
  addNumber(text.has_value() ? 1 : 0);
  if (text)
  {
    addText(*text);
  }
}

std::uint64_t Fnv1a::value() const noexcept
{
  return hash_;
}

std::string Fnv1a::hex() const noexcept
{
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string hexText;
  hexText.reserve(16);
  for (std::int32_t shift = 60; shift >= 0; shift -= 4)
  {
    hexText.push_back(boxpp::charAt(kDigits, (hash_ >> shift) & 0xF));
  }
  return hexText;
}

} // namespace ledger
