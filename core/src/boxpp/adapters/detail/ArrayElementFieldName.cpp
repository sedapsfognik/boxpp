#include <boxpp/adapters/detail/ArrayElementFieldName.hpp>

namespace boxpp::detail
{

const std::string& arrayElementFieldName() noexcept
{
  static const std::string name = "value";
  return name;
}

} // namespace boxpp::detail
