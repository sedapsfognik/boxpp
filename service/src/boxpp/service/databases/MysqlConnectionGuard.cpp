#include <memory>
#include <utility>

#include <boxpp/service/databases/MysqlConnectionGuard.hpp>

namespace boxpp
{

MysqlConnectionGuard::MysqlConnectionGuard(std::shared_ptr<sqlpp::mysql::connection> connection, Release release) noexcept
  : connection_(std::move(connection))
  , release_(std::move(release))
{
}

MysqlConnectionGuard::~MysqlConnectionGuard() noexcept
{
  if (connection_ && release_)
  {
    release_(connection_);
  }
}

MysqlConnectionGuard::MysqlConnectionGuard(MysqlConnectionGuard&& other) noexcept
  : connection_(std::move(other.connection_))
  , release_(std::move(other.release_))
{
  other.connection_ = nullptr;
  other.release_    = nullptr;
}

sqlpp::mysql::connection& MysqlConnectionGuard::operator*() noexcept
{
  return *connection_;
}

sqlpp::mysql::connection* MysqlConnectionGuard::operator->() noexcept
{
  return connection_.get();
}

} // namespace boxpp
