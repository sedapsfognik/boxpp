#include "service/DemoService.hpp"

boxpp::ServiceResult<NoteList> DemoService::listNotes() noexcept
{
  return boxpp::ServiceResult<NoteList>::of(storage_.listNotes());
}
