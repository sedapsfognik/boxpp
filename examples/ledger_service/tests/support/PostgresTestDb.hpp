#pragma once

#include "ledger/storage/PostgresStorage.hpp"
#include "support/CreatedTestDb.hpp"
#include "support/TestConnection.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include <boxpp/service/storage/StorageResult.hpp>
#include <sqlpp11/postgresql/connection.h>

namespace ledger::test
{

// A fresh database with the service's migrations (db/ledger/migrations) applied, the way dbmate
// applies them; dropped in the destructor.
class PostgresTestDb
{
public:
  // Only PostgresTestDb can make a key, so only create() builds one (through std::make_unique,
  // which needs a public constructor).
  class ConstructKey
  {
    friend class PostgresTestDb;
    explicit ConstructKey() noexcept = default;
  };

  PostgresTestDb(ConstructKey, std::unique_ptr<sqlpp::postgresql::connection> admin) noexcept;
  ~PostgresTestDb() noexcept;

  // A statement that fails is kept in failure().
  static CreatedTestDb create() noexcept;

  const std::optional<boxpp::StorageFailure>& failure() const noexcept;
  TestConnection connect() const noexcept;
  std::shared_ptr<pg::PostgresStorage> storage() const noexcept;
  const std::string& name() const noexcept;

private:
  void migrate() noexcept;
  // Keeps `status` as failure() when it is the first statement that failed.
  void keepFirstFailure(const boxpp::StorageResult<void>& status) noexcept;

  static inline std::atomic<std::uint32_t> counter_{0};
  std::string name_;
  std::unique_ptr<sqlpp::postgresql::connection> admin_;
  std::optional<boxpp::StorageFailure> failure_;
};

} // namespace ledger::test
