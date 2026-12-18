#include "service/DemoService.hpp"

#include <optional>

boxpp::ServiceResult<std::optional<Note>> DemoService::getNoteLookup(const boxpp::Uuid& publicId) noexcept
{
  return boxpp::ServiceResult<std::optional<Note>>::of(storage_.getNote(publicId));
}
