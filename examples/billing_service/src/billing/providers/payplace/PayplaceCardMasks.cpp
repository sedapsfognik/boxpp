#include "billing/providers/payplace/PayplaceCardMasks.hpp"

#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing::providers::payplace
{

namespace
{

bool isDigit(char character) noexcept
{
  return character >= '0' && character <= '9';
}

bool startsWith(std::string_view text, std::string_view start) noexcept
{
  return text.size() >= start.size() && boxpp::slice(text, 0, start.size()) == start;
}

bool endsWith(std::string_view text, std::string_view end) noexcept
{
  return text.size() >= end.size() && boxpp::slice(text, text.size() - end.size()) == end;
}

/// Each run of '*' as one '+'.
std::string starsAsPlus(std::string_view mask) noexcept
{
  std::string replaced;
  replaced.reserve(mask.size());
  bool inStars = false;
  for (const char character : mask)
  {
    if (character == '*')
    {
      if (!inStars)
      {
        replaced.push_back('+');
      }
      inStars = true;
      continue;
    }
    inStars = false;
    replaced.push_back(character);
  }
  return replaced;
}

} // namespace

std::string normalizedCardMask(std::string_view payplaceMask) noexcept
{
  // Today's regex ^(\d{6})\d*\+(.*): six digits, any more digits, a '+', the rest.
  const std::string mask       = starsAsPlus(payplaceMask);
  constexpr std::uint64_t kept = 6;
  std::uint64_t index          = 0;
  while (index < mask.size() && isDigit(boxpp::charAt(mask, index)))
  {
    ++index;
  }
  if (index < kept || boxpp::charAt(mask, index) != '+')
  {
    return mask;
  }
  return std::string(boxpp::slice(mask, 0, kept)) + "+" + std::string(boxpp::slice(mask, index + 1));
}

std::string_view maskPrefix(std::string_view mask) noexcept
{
  const std::uint64_t plus = mask.find('+');
  return plus == std::string_view::npos ? mask : boxpp::slice(mask, 0, plus);
}

std::string_view maskSuffix(std::string_view mask) noexcept
{
  const std::uint64_t plus = mask.find('+');
  return plus == std::string_view::npos ? std::string_view{} : boxpp::slice(mask, plus + 1);
}

bool cardMaskMatches(std::string_view storedMask, std::string_view prefix, std::string_view suffix) noexcept
{
  if (storedMask.find('*') != std::string_view::npos || storedMask.find('+') == std::string_view::npos)
  {
    return false;
  }
  const std::string_view storedPrefix = maskPrefix(storedMask);
  const std::string_view storedSuffix = maskSuffix(storedMask);
  if (storedPrefix.empty() && storedSuffix.empty())
  {
    return false;
  }
  const bool prefixMatches = storedPrefix.empty() || startsWith(prefix, storedPrefix);
  const bool suffixMatches = storedSuffix.empty() || endsWith(suffix, storedSuffix);
  return prefixMatches && suffixMatches;
}

bool cardMaskMatchesCardNumber(std::string_view storedMask, std::string_view cardNumber) noexcept
{
  return cardMaskMatches(storedMask, cardNumber, cardNumber);
}

std::string maskedIban(std::string_view iban) noexcept
{
  std::string clean;
  clean.reserve(iban.size());
  for (const char character : iban)
  {
    if (character != ' ')
    {
      clean.push_back(character);
    }
  }
  if (clean.size() < 12)
  {
    return clean;
  }
  return std::string(boxpp::slice(clean, 0, 8)) + "+" + std::string(boxpp::slice(clean, clean.size() - 4));
}

std::string maskedCardNumber(std::string_view cardNumber) noexcept
{
  if (cardNumber.size() <= 10)
  {
    return std::string(cardNumber.size(), '*');
  }
  return std::string(boxpp::slice(cardNumber, 0, 6)) + std::string(cardNumber.size() - 10, '*') + std::string(boxpp::slice(cardNumber, cardNumber.size() - 4));
}

} // namespace billing::providers::payplace
