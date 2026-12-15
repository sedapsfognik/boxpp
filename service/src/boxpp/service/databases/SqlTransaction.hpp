#pragma once

// boxpp::SqlTransaction — one unit of work on a PostgreSQL connection borrowed from a pool
// (PostgresClient::acquireConnection), and the one place a storage catches sqlpp11, which throws.
//
//   std::optional<boxpp::PostgresConnectionGuard> guard = database.acquireConnection();
//   if (!guard) { return boxpp::Outcome<T>::fail(boxpp::unavailable("postgres 'billing' is not connected")); }
//   boxpp::SqlTransaction sql(std::move(*guard), "postgres 'billing'");
//   if (const std::optional<boxpp::Failure> begun = sql.begin(std::chrono::seconds(2))) { return …fail(*begun); }
//   boxpp::Outcome<T> outcome = work(sql);          // queries through sql.run() / sql.guarded()
//   if (!outcome.ok()) { sql.rollback(); return outcome; }
//   if (const std::optional<boxpp::Failure> committed = sql.commit()) { return …fail(*committed); }
//
// Without begin() it is a connection for several reads, outside a transaction. A transaction that
// began and neither committed nor rolled back is rolled back when the SqlTransaction goes, and the
// connection goes back to its pool.
//
// What sqlpp11 throws becomes a boxpp::Failure naming the database: Unavailable for a broken
// connection ("<database> connection: …") or a dead transaction, which the caller may retry whole
// (a deadlock, a serialization failure, a lock timeout: "<database> busy: …"), Internal for anything
// else ("<database>: …").

#include "generated/cpp/boxpp/Failure.hpp"

#include <chrono>
#include <functional>
#include <optional>
#include <string>

#include <boxpp/service/Outcome.hpp>
#include <boxpp/service/databases/PostgresConnectionGuard.hpp>

namespace boxpp
{

class SqlTransaction
{
public:
  /// The connection `guard` lends, of the database `database` names in failures ("postgres 'billing'").
  SqlTransaction(PostgresConnectionGuard guard, std::string database) noexcept;
  SqlTransaction(const SqlTransaction&)            = delete;
  SqlTransaction& operator=(const SqlTransaction&) = delete;
  /// Rolls back a transaction that began and didn't end.
  ~SqlTransaction() noexcept;

  /// BEGIN, then SET LOCAL lock_timeout: each statement of the transaction waits at most `lockTimeout`
  /// for a lock, and a request that can't get its row answers Unavailable instead of queueing. Rolled
  /// back when the second fails.
  std::optional<Failure> begin(std::chrono::milliseconds lockTimeout) noexcept;
  /// COMMIT; rolled back when it fails.
  std::optional<Failure> commit() noexcept;
  /// ROLLBACK (its own failure aside: the transaction is over either way).
  void rollback() noexcept;

  /// One raw statement with no result (an advisory lock), guarded.
  std::optional<Failure> execute(const std::string& sql) noexcept;

  /// `work` (sqlpp11 statements on connection()), what it throws as its Failure.
  std::optional<Failure> guarded(const std::function<std::optional<Failure>()>& work) const noexcept;
  /// The same for work with a value: its Outcome, or the Failure for what it threw.
  template<typename T, typename Work>
  Outcome<T> run(const Work& work) const noexcept;

  /// The borrowed connection. Statements on it run inside run() or guarded().
  sqlpp::postgresql::connection& connection() noexcept;

  /// A dead transaction (a deadlock, a serialization failure, a lock timeout): retried whole, it may
  /// pass. sqlpp11 reports their SQLSTATEs only in PostgreSQL's message text.
  static bool retryable(const std::string& message) noexcept;

private:
  PostgresConnectionGuard guard_;
  std::string database_;
  bool open_ = false; // BEGIN ran, COMMIT or ROLLBACK not yet
};

} // namespace boxpp

#include <boxpp/service/databases/SqlTransaction.tpp>
