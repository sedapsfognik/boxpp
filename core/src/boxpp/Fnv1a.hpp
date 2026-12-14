#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// FNV-1a 64: a stable 64-bit digest of what is added to it, the same on every machine and in every
/// build. Not cryptographic: it only has to tell two inputs apart (two requests, two models) and
/// spread them. A digest that is stored (a request hash, a model's digest() in a key) depends on the
/// bytes added and their order, so a caller never changes them.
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
  // Its shortest exact decimal text (std::to_chars), as addText: the same number, the same bytes.
  void addFloat(double number) noexcept;

  std::uint64_t value() const noexcept;
  // 16 lowercase hex digits, most significant first.
  std::string hex() const noexcept;

private:
  std::uint64_t hash_ = 1469598103934665603ULL;
};

} // namespace boxpp
