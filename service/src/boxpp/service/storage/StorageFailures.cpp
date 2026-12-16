#include "generated/cpp/boxpp/StorageFailureValidator.hpp"

#include <string>

#include <boxpp/Fatal.hpp>
#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/storage/StorageFailures.hpp>

#include <string_view>

namespace boxpp
{

StorageFailure storageFailure(const StorageFault fault, const std::string& message) noexcept
{
  const CreateResult<StorageFailure> made = StorageFailureValidator::create(StorageFailure::Fields{
    .fault   = fault,
    .message = message.empty() ? std::string("storage failure") : message,
  });
  if (!made.model)
  {
    // StorageFailure's fields have no constraints: every fault and message is valid.
    fatal("boxpp::storageFailure: StorageFailure refused: " + made.error.value_or("no model"));
  }

  return *made.model;
}

StorageFailure notConnected(const std::string_view database) noexcept
{
  return storageFailure(StorageFault::Failed, std::string(database) + " is not connected");
}

} // namespace boxpp
