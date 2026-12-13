#include <boxpp/adapters/CommitResult.hpp>

namespace boxpp
{

bool CommitResult::ok() const noexcept
{
  return !error.has_value();
}

} // namespace boxpp
