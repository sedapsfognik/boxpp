#include "service/DemoService.hpp"

#include <optional>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

boxpp::ServiceResult<Note> DemoService::findNote(const boxpp::Uuid& publicId) noexcept
{
  const boxpp::StorageResult<std::optional<Note>> found = storage_.findNote(publicId);
  const std::optional<Note>* const note                 = boxpp::valueOf(found);
  if (!note)
  {
    return boxpp::ServiceResult<Note>::ofError(boxpp::asServiceError(boxpp::errorOf(found)));
  }

  if (!*note)
  {
    return boxpp::ServiceResult<Note>::ofError(boxpp::notFound("no note with public id " + publicId.value(), "NOTE_NOT_FOUND"));
  }

  return boxpp::ServiceResult<Note>::of(**note);
}
