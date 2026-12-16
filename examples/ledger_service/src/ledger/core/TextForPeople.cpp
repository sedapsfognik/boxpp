#include "ledger/core/TextForPeople.hpp"

#include "ledger/core/ExpectValid.hpp"

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

namespace
{

// The longest Refusal and Message (protocol/spec/types).
constexpr std::uint64_t kMaxRefusal = 1024;
constexpr std::uint64_t kMaxMessage = 65536;

// A UTF-8 continuation byte (10xxxxxx): never the first byte of a character.
bool continuesCharacter(const char character) noexcept
{
  return (static_cast<std::uint8_t>(character) & 0xC0) == 0x80;
}

} // namespace

std::string cutToBytes(const std::string& words, const std::uint64_t maxBytes) noexcept
{
  if (words.empty())
  {
    return "-";
  }

  if (words.size() <= maxBytes)
  {
    return words;
  }

  std::uint64_t end = maxBytes;
  while (end > 0 && continuesCharacter(boxpp::charAt(words, end)))
  {
    --end;
  }

  return end == 0 ? std::string(boxpp::slice(words, 0, maxBytes)) : std::string(boxpp::slice(words, 0, end));
}

Refusal asRefusal(const std::string& why) noexcept
{
  return expectValid(Refusal::create(cutToBytes(why, kMaxRefusal)), "a refusal cut to its type");
}

Message asMessage(const std::string& words) noexcept
{
  return expectValid(Message::create(cutToBytes(words, kMaxMessage)), "a message cut to its type");
}

} // namespace ledger
