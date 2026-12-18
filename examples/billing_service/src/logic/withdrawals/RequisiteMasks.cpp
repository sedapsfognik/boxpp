#include "logic/withdrawals/RequisiteMasks.hpp"

#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

#include <string_view>

namespace billing::withdrawals
{

std::string getMaskIban(const std::string& iban) noexcept
{
  std::string clean;
  for (const char character : iban)
  {
    if (character != ' ')
    {
      clean.push_back(character);
    }
  }

  const std::uint64_t size = clean.size();
  if (size < 12)
  {
    return clean;
  }

  return std::string(boxpp::slice(clean, 0, 8)) + "+" + std::string(boxpp::slice(clean, size - 4));
}

bool ibanMaskMatchesIban(const std::string& getStoredAccount, const std::string& iban) noexcept
{
  return getMaskIban(storedAccount) == getMaskIban(iban);
}

bool cardMaskMatchesPrefixSuffix(const std::string& storedMask, const std::string& prefix, const std::string& suffix) noexcept
{
  if (storedMask.find('*') != std::string::npos)
  {
    return false;
  }

  const std::uint64_t plusAt = storedMask.find('+');
  if (plusAt == std::string::npos)
  {
    return false;
  }

  const std::string_view storedPrefix = boxpp::slice(storedMask, 0, plusAt);
  const std::string_view storedSuffix = boxpp::slice(storedMask, plusAt + 1);
  if (storedPrefix.empty() && storedSuffix.empty())
  {
    return false;
  }

  const std::uint64_t prefixSize       = prefix.size();
  const std::uint64_t suffixSize       = suffix.size();
  const std::uint64_t storedPrefixSize = storedPrefix.size();
  const std::uint64_t storedSuffixSize = storedSuffix.size();
  const bool prefixOk                  = storedPrefix.empty() || (prefixSize >= storedPrefixSize && boxpp::slice(prefix, 0, storedPrefixSize) == storedPrefix);
  const bool suffixOk = storedSuffix.empty() || (suffixSize >= storedSuffixSize && boxpp::slice(suffix, suffixSize - storedSuffixSize) == storedSuffix);
  return prefixOk && suffixOk;
}

bool cardMaskMatchesCardNumber(const std::string& storedMask, const std::string& cardNumber) noexcept
{
  return cardMaskMatchesPrefixSuffix(storedMask, cardNumber, cardNumber);
}

} // namespace billing::withdrawals
