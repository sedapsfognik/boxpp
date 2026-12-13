#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace ledger
{

// FNV-1a 64. Not cryptographic: it only has to tell two inputs apart (two requests, two hands) and
// spread them. The request hash and the shard of a busy account are stored or posted to, so the
// bytes each caller adds, and their order, never change.
class Fnv1a
{
public:
  void addByte(std::uint8_t byte) noexcept;
  // Least significant byte first: the bytes of the value in memory on the little-endian machines
  // the hashes were first computed on, so a stored request hash keeps matching.
  void addNumber(std::uint64_t number) noexcept;
  // Its length (addNumber), then its bytes.
  void addText(const std::string& text) noexcept;
  // 1 and the text when there is one, else 0.
  void addOptionalText(const std::optional<std::string>& text) noexcept;

  std::uint64_t value() const noexcept;
  // 16 lowercase hex digits, most significant first.
  std::string hex() const noexcept;

private:
  std::uint64_t hash_ = 1469598103934665603ULL;
};

} // namespace ledger
