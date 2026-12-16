#include <utility>

#include <boxpp/service/storage/StorageResult.hpp>

namespace boxpp
{

StorageResult<void> StorageResult<void>::of() noexcept
{
  return StorageResult{
    .failure = std::nullopt,
  };
}

StorageResult<void> StorageResult<void>::fail(StorageFailure failure) noexcept
{
  return StorageResult{
    .failure = std::move(failure),
  };
}

StorageResult<void> StorageResult<void>::fail(const StorageFault fault, const std::string& message) noexcept
{
  return fail(storageFailure(fault, message));
}

bool StorageResult<void>::ok() const noexcept
{
  return !failure.has_value();
}

} // namespace boxpp
