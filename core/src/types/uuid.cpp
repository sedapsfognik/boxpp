#include <boxpp/types/uuid.hpp>

#include <cstdio>
#include <random>

namespace boxpp
{

namespace
{

bool isHex(char c) noexcept
{
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// 8-4-4-4-12 hexadecimal digits — the same rule as spec/types/uuid.yaml's pattern.
bool isUuidText(const std::string& s) noexcept
{
  if (s.size() != 36)
  {
    return false;
  }
  for (std::size_t i = 0; i < s.size(); ++i)
  {
    const bool hyphen = (i == 8 || i == 13 || i == 18 || i == 23);
    if (hyphen ? s[i] != '-' : !isHex(s[i]))
    {
      return false;
    }
  }
  return true;
}

} // namespace

ValueResult<Uuid> Uuid::create(std::string value) noexcept
{
  if (!isUuidText(value))
  {
    return { std::nullopt, std::string("must be a UUID (xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx, hexadecimal digits)") };
  }
  return { Uuid(std::move(value)), std::nullopt };
}

Uuid Uuid::generate()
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
  return Uuid(std::string(buf));
}

} // namespace boxpp
