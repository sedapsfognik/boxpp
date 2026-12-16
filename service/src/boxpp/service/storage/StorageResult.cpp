#include <utility>

#include <boxpp/service/storage/StorageResult.hpp>

namespace boxpp
{

StorageResult<void> StorageResult<void>::of() noexcept
{
  return StorageResult{
    .error = std::nullopt,
  };
}

StorageResult<void> StorageResult<void>::ofError(StorageError failure) noexcept
{
  return StorageResult{
    .error = std::move(failure),
  };
}

StorageResult<void> StorageResult<void>::ofError(const StorageErrorType type, const std::string& message) noexcept
{
  return ofError(storageError(type, message));
}

bool StorageResult<void>::ok() const noexcept
{
  return !failure.has_value();
}

} // namespace boxpp
