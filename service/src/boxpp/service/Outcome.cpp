#include <optional>
#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/Outcome.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace boxpp
{

Outcome<void> Outcome<void>::of() noexcept
{
  return Outcome{
    .failure = std::nullopt,
  };
}

Outcome<void> Outcome<void>::of(const StorageResult<void>& stored) noexcept
{
  return stored.ok() ? of() : fail(asFailure(failureOf(stored)));
}

Outcome<void> Outcome<void>::fail(Failure failure) noexcept
{
  return Outcome{
    .failure = std::move(failure),
  };
}

Outcome<void> Outcome<void>::fail(const StorageFailure& failure) noexcept
{
  return fail(asFailure(failure));
}

bool Outcome<void>::ok() const noexcept
{
  return !failure.has_value();
}

} // namespace boxpp
