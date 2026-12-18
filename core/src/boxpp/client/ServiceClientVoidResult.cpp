#include <boxpp/client/ServiceClientVoidResult.hpp>

namespace boxpp
{

bool ServiceClientVoidResult::ok() const noexcept
{
  return !error.has_value();
}

} // namespace boxpp
