#include "logic/operations/Shards.hpp"

#include <string>

#include <boxpp/Fnv1a.hpp>

namespace ledger::operations
{

namespace
{

std::uint32_t getShardOfText(const std::string& text, const std::uint32_t shards) noexcept
{
  if (shards <= 1)
  {
    return 0;
  }

  boxpp::Fnv1a hash;
  for (const std::uint8_t byte : text)
  {
    hash.addByte(byte);
  }

  return static_cast<std::uint32_t>(hash.value() % shards); // below `shards`, a std::uint32_t
}

// A uuid's text in lower case: only A-F can be upper case in a valid one.
std::string lowerCaseUuid(const std::string& text) noexcept
{
  std::string lower = text;
  for (char& character : lower)
  {
    if (character >= 'A' && character <= 'F')
    {
      character = static_cast<char>(character - 'A' + 'a');
    }
  }

  return lower;
}

} // namespace

std::uint32_t getShard(const ExternalRefId& id, const std::uint32_t shards) noexcept
{
  return getShardOfText(id.value(), shards);
}

std::uint32_t getShard(const boxpp::Uuid& transactionId, const std::uint32_t shards) noexcept
{
  return getShardOfText(lowerCaseUuid(transactionId.value()), shards);
}

std::uint32_t getShard(const PlayerId& playerId, const std::uint32_t shards) noexcept
{
  return getShardOfText(playerId.toString(), shards);
}

std::uint32_t getShard(const OwnerId& ownerId, const std::uint32_t shards) noexcept
{
  return getShardOfText(ownerId.toString(), shards);
}

} // namespace ledger::operations
