#include "generated/cpp/boxpp/StorageErrorValidator.hpp"

#include <string>

#include <boxpp/Fatal.hpp>
#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/storage/StorageErrors.hpp>

#include <string_view>

namespace boxpp
{

StorageError storageError(const StorageErrorType type, const std::string& message) noexcept
{
  const CreateResult<StorageError> made = StorageErrorValidator::create(StorageError::Fields{
    .type    = type,
    .message = message.empty() ? std::string("storage failure") : message,
  });
  if (!made.model)
  {
    // StorageError's fields have no constraints: every type and message is valid.
    fatal("boxpp::storageError: StorageError refused: " + made.error.value_or("no model"));
  }

  return *made.model;
}

StorageError notConnected(const std::string_view database) noexcept
{
  return storageError(StorageErrorType::Unavailable, std::string(database) + " is not connected");
}

} // namespace boxpp
