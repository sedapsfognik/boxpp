#include "service/DemoService.hpp"

#include <cstdint>

boxpp::ServiceResult<NoteList> DemoService::getLatestNotes(const std::uint32_t limit) noexcept
{
  return boxpp::ServiceResult<NoteList>::of(storage_.getLatestNotes(limit));
}
