#include <boxpp/adapters/sql/PostgresSqlppResultReader.hpp>

namespace boxpp
{

std::string_view PostgresSqlppResultReader::getMimeType() const noexcept
{
  return "application/x-postgres-result";
}

} // namespace boxpp
