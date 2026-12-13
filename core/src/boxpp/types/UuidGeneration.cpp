#include <array>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>

#include <boxpp/types/UuidGeneration.hpp>

namespace boxpp
{

Uuid generateUuid() noexcept
{
  // One generator per thread, seeded from the OS entropy source.
  thread_local std::mt19937_64 rng = []
  {
    std::random_device rd;
    std::seed_seq seed{rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd()};
    return std::mt19937_64(seed);
  }();

  const uint64_t hi = (rng() & 0xFFFFFFFFFFFF0FFFull) | 0x0000000000004000ull; // version 4
  const uint64_t lo = (rng() & 0x3FFFFFFFFFFFFFFFull) | 0x8000000000000000ull; // variant 10xx

  std::array<char, 37> buf{};
  std::snprintf(buf.data(),
                buf.size(),
                "%08" PRIx32 "-%04" PRIx32 "-%04" PRIx32 "-%04" PRIx32 "-%012" PRIx64,
                static_cast<std::uint32_t>(hi >> 32),
                static_cast<std::uint32_t>((hi >> 16) & 0xFFFF),
                static_cast<std::uint32_t>(hi & 0xFFFF),
                static_cast<std::uint32_t>(lo >> 48),
                static_cast<std::uint64_t>(lo & 0xFFFFFFFFFFFFull));
  return detail::StrongTypeAccess::make<Uuid>(std::string(buf.data()));
}

} // namespace boxpp
