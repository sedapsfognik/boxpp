#include <memory>
#include <utility>

#include <boxpp/service/storage/postgres/PostgresConnectionGuard.hpp>

namespace boxpp
{

PostgresConnectionGuard::PostgresConnectionGuard(std::shared_ptr<sqlpp::postgresql::connection> connection, Release release) noexcept
  : connection_(std::move(connection))
  , release_(std::move(release))
{
}

PostgresConnectionGuard::~PostgresConnectionGuard() noexcept
{
  if (connection_ && release_)
  {
    release_(connection_);
  }
}

PostgresConnectionGuard::PostgresConnectionGuard(PostgresConnectionGuard&& other) noexcept
  : connection_(std::move(other.connection_))
  , release_(std::move(other.release_))
{
  other.connection_ = nullptr;
  other.release_    = nullptr;
}

sqlpp::postgresql::connection& PostgresConnectionGuard::operator*() noexcept
{
  return *connection_;
}

sqlpp::postgresql::connection* PostgresConnectionGuard::operator->() noexcept
{
  return connection_.get();
}

} // namespace boxpp
