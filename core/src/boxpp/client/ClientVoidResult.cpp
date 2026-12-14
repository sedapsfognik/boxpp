#include <boxpp/client/ClientVoidResult.hpp>

namespace boxpp
{

bool ClientVoidResult::ok() const noexcept
{
  return !error.has_value();
}

} // namespace boxpp
