#include <optional>
#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace boxpp
{

ServiceResult<void> ServiceResult<void>::of() noexcept
{
  return ServiceResult{
    .error = std::nullopt,
  };
}

ServiceResult<void> ServiceResult<void>::of(const StorageResult<void>& stored) noexcept
{
  return stored.ok() ? of() : ofError(asServiceError(errorOf(stored)));
}

ServiceResult<void> ServiceResult<void>::ofError(ServiceError failure) noexcept
{
  return ServiceResult{
    .error = std::move(failure),
  };
}

ServiceResult<void> ServiceResult<void>::ofError(const StorageError& failure) noexcept
{
  return ofError(asServiceError(failure));
}

bool ServiceResult<void>::ok() const noexcept
{
  return !failure.has_value();
}

} // namespace boxpp
