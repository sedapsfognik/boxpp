#include <boxpp/model/WriteResult.hpp>

namespace boxpp
{

bool WriteResult<void>::ok() const noexcept
{
  return !error.has_value();
}

} // namespace boxpp
