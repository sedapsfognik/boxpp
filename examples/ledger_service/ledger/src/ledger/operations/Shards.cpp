#include "ledger/operations/Shards.hpp"

#include <boxpp/Fnv1a.hpp>

namespace ledger::operations
{

std::uint32_t shardOf(const ExternalRefId& id, const std::uint32_t shards) noexcept
{
  if (shards <= 1)
  {
    return 0;
  }
  boxpp::Fnv1a hash;
  for (const std::uint8_t byte : id.value())
  {
    hash.addByte(byte);
  }
  return static_cast<std::uint32_t>(hash.value() % shards); // below `shards`, a std::uint32_t
}

} // namespace ledger::operations
