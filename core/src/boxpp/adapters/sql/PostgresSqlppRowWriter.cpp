#include <boxpp/adapters/sql/PostgresSqlppRowWriter.hpp>

namespace boxpp
{

PostgresSqlppRowWriter::PostgresSqlppRowWriter() noexcept = default;

PostgresSqlppRowWriter::PostgresSqlppRowWriter(const uint64_t id) noexcept : SqlppRowWriterBase(id)
{
}

std::string_view PostgresSqlppRowWriter::getMimeType() const noexcept
{
  return "application/x-postgres-row";
}

} // namespace boxpp
