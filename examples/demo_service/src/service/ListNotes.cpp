#include "service/DemoService.hpp"

boxpp::ServiceResult<NoteList> DemoService::getNotes() noexcept
{
  return boxpp::ServiceResult<NoteList>::of(storage_.getNotes());
}
