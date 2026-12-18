#include "service/DemoService.hpp"

#include <boxpp/service/ResultMacros.hpp>

boxpp::ServiceResult<Note> DemoService::getNote(const boxpp::Uuid& publicId) noexcept
{
  const auto note = OR_404(storage_.getNote(publicId), "NOTE_NOT_FOUND", "no note with public id " + publicId.value());
  return boxpp::ServiceResult<Note>::of(note);
}
