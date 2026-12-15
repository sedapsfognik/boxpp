#include <boxpp/adapters/DataReader.hpp>

namespace boxpp
{

std::optional<std::string> DataReader::unknownField(const std::vector<std::string_view>& /*known*/) const noexcept
{
  return std::nullopt;
}

} // namespace boxpp
