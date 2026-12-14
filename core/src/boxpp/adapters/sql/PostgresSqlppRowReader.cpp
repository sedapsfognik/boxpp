#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>

namespace boxpp
{

std::string_view PostgresSqlppRowReader::getMimeType() const noexcept
{
  return "application/x-postgres-row";
}

} // namespace boxpp
