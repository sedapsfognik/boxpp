#include <boxpp/service/Failure.hpp>

namespace boxpp
{

Failure::operator std::optional<ServiceError>() const noexcept
{
  return error;
}

} // namespace boxpp
