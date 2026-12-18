#include "psps/payplace/PayplacePurposeText.hpp"

#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing::psps::payplace
{

namespace
{

bool isDigit(char character) noexcept
{
  return character >= '0' && character <= '9';
}

bool isSpace(char character) noexcept
{
  return character == ' ' || character == '\t' || character == '\n' || character == '\r' || character == '\f' || character == '\v';
}

/// How many digits start at `position`.
std::uint64_t getDigitsAt(std::string_view text, std::uint64_t position) noexcept
{
  std::uint64_t count = 0;
  while (position + count < text.size() && isDigit(boxpp::charAt(text, position + count)))
  {
    ++count;
  }

  return count;
}

} // namespace

std::string getIbanInPurpose(std::string_view purpose) noexcept
{
  constexpr std::uint64_t ibanDigits = 27;
  std::uint64_t position             = purpose.find("UA");
  while (position != std::string_view::npos)
  {
    if (getDigitsAt(purpose, position + 2) >= ibanDigits)
    {
      return std::string(boxpp::slice(purpose, position, 2 + ibanDigits));
    }

    position = purpose.find("UA", position + 1);
  }

  return {};
}

std::string getTaxIdInPurpose(std::string_view purpose) noexcept
{
  constexpr std::uint64_t taxIdDigits = 10;
  std::uint64_t position              = 0;
  while (position < purpose.size())
  {
    const std::uint64_t digitsAt = getDigitsAt(purpose, position);
    if (digitsAt == taxIdDigits)
    {
      return std::string(boxpp::slice(purpose, position, taxIdDigits));
    }

    position += digitsAt > 0 ? digitsAt : 1;
  }

  return {};
}

std::string getFullNameInPurpose(std::string_view purpose, std::string_view storedName) noexcept
{
  constexpr std::string_view payerMarker = "Платник ";
  constexpr std::string_view taxIdMarker = "ІПН ";
  const std::uint64_t payer              = purpose.find(payerMarker);
  if (payer != std::string_view::npos)
  {
    const std::uint64_t nameStart = payer + payerMarker.size();
    const std::uint64_t nameEnd   = purpose.find(taxIdMarker, nameStart);
    if (nameEnd != std::string_view::npos)
    {
      return trimmed(boxpp::slice(purpose, nameStart, nameEnd - nameStart));
    }
  }

  const std::uint64_t slash = purpose.find('/');
  if (slash != std::string_view::npos && slash > 0)
  {
    return trimmed(boxpp::slice(purpose, 0, slash));
  }

  if (!storedName.empty() && purpose.find(storedName) != std::string_view::npos)
  {
    return std::string(storedName);
  }

  return {};
}

std::string trimmed(std::string_view text) noexcept
{
  std::uint64_t begin = 0;
  while (begin < text.size() && isSpace(boxpp::charAt(text, begin)))
  {
    ++begin;
  }

  std::uint64_t end = text.size();
  while (end > begin && isSpace(boxpp::charAt(text, end - 1)))
  {
    --end;
  }

  return std::string(boxpp::slice(text, begin, end - begin));
}

} // namespace billing::psps::payplace
