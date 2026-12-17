#include "service/DemoService.hpp"

#include <cstdint>

boxpp::ServiceResult<NoteList> DemoService::latestNotes(const std::uint32_t limit) noexcept
{
  return boxpp::ServiceResult<NoteList>::of(storage_.latestNotes(limit));
}
