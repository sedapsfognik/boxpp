#include <boxpp/types/uuid.hpp>

#include <cstdio>
#include <random>
#include <string>

namespace boxpp
{

Uuid generateUuid()
{
  // One generator per thread, seeded from the OS entropy source.
  thread_local std::mt19937_64 rng = []
  {
    std::random_device rd;
    std::seed_seq seed{ rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd() };
    return std::mt19937_64(seed);
  }();

  const uint64_t hi = (rng() & 0xFFFFFFFFFFFF0FFFull) | 0x0000000000004000ull; // version 4
  const uint64_t lo = (rng() & 0x3FFFFFFFFFFFFFFFull) | 0x8000000000000000ull; // variant 10xx

  char buf[37];
  std::snprintf(buf,
                sizeof(buf),
                "%08x-%04x-%04x-%04x-%012llx",
                static_cast<unsigned>(hi >> 32),
                static_cast<unsigned>((hi >> 16) & 0xFFFF),
                static_cast<unsigned>(hi & 0xFFFF),
                static_cast<unsigned>(lo >> 48),
                static_cast<unsigned long long>(lo & 0xFFFFFFFFFFFFull));
  return detail::StrongTypeAccess::make<Uuid>(std::string(buf));
}

} // namespace boxpp
