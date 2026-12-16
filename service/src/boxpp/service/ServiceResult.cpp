#include <optional>
#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace boxpp
{

ServiceResult<void> ServiceResult<void>::of() noexcept
{
  return ServiceResult{
    .failure = std::nullopt,
  };
}

ServiceResult<void> ServiceResult<void>::of(const StorageResult<void>& stored) noexcept
{
  return stored.ok() ? of() : fail(asFailure(failureOf(stored)));
}

ServiceResult<void> ServiceResult<void>::fail(Failure failure) noexcept
{
  return ServiceResult{
    .failure = std::move(failure),
  };
}

ServiceResult<void> ServiceResult<void>::fail(const StorageFailure& failure) noexcept
{
  return fail(asFailure(failure));
}

bool ServiceResult<void>::ok() const noexcept
{
  return !failure.has_value();
}

} // namespace boxpp
