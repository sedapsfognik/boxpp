#include <array>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>

#include <boxpp/types/StrongTypeAccess.hpp>
#include <boxpp/types/UuidGeneration.hpp>

namespace boxpp
{

namespace
{

// A generator seeded from the OS entropy source.
std::mt19937_64 seededGenerator() noexcept
{
  std::random_device entropy;
  std::seed_seq seed{entropy(), entropy(), entropy(), entropy(), entropy(), entropy(), entropy(), entropy()};
  return std::mt19937_64(seed);
}

} // namespace

Uuid generateUuid() noexcept
{
  // One generator per thread.
  thread_local std::mt19937_64 generator = seededGenerator();

  const uint64_t high = (generator() & 0xFFFFFFFFFFFF0FFFull) | 0x0000000000004000ull; // version 4
  const uint64_t low  = (generator() & 0x3FFFFFFFFFFFFFFFull) | 0x8000000000000000ull; // variant 10xx

  std::array<char, 37> text{};
  std::snprintf(text.data(),
                text.size(),
                "%08" PRIx32 "-%04" PRIx32 "-%04" PRIx32 "-%04" PRIx32 "-%012" PRIx64,
                static_cast<std::uint32_t>(high >> 32),
                static_cast<std::uint32_t>((high >> 16) & 0xFFFF),
                static_cast<std::uint32_t>(high & 0xFFFF),
                static_cast<std::uint32_t>(low >> 48),
                static_cast<std::uint64_t>(low & 0xFFFFFFFFFFFFull));
  return detail::StrongTypeAccess::make<Uuid>(std::string(text.data()));
}

} // namespace boxpp
