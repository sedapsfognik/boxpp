#include <optional>
#include <utility>

#include <boxpp/service/Outcome.hpp>

namespace boxpp
{

Outcome<void> Outcome<void>::of() noexcept
{
  return Outcome{
    .failure = std::nullopt,
  };
}

Outcome<void> Outcome<void>::fail(Failure failure) noexcept
{
  return Outcome{
    .failure = std::move(failure),
  };
}

bool Outcome<void>::ok() const noexcept
{
  return !failure.has_value();
}

} // namespace boxpp
