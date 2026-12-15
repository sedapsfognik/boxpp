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
//
// At-least-once calls (docs/proposals/OUTBOX.md) are written in the transaction, in boxpp_outbox:
// `sql.atLeastOnce(client).<endpoint>(…)`, the same call as the client's, writes instead of sending, and
// commits or rolls back with the business rows. A SqlTransaction begun with the service's Outbox
// delivers the calls it wrote right after its commit, on this thread and this connection; the Outbox's
// retry job sends again what that didn't deliver.

#include "generated/cpp/boxpp/Failure.hpp"
#include "generated/cpp/boxpp/NewOutboxCallData.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/Outcome.hpp>
#include <boxpp/service/databases/PostgresConnectionGuard.hpp>
#include <boxpp/service/outbox/OutboxWriter.hpp>
#include <boxpp/service/outbox/RmqAtLeastOnce.hpp>

namespace boxpp
{

class Outbox;
class RmqClient;

class SqlTransaction final : public OutboxWriter
{
public:
  /// The connection `guard` lends, of the database `database` names in failures ("postgres 'billing'").
  SqlTransaction(PostgresConnectionGuard guard, std::string database) noexcept;
  /// The same, for a service that makes at-least-once calls: they are written in this database's
  /// boxpp_outbox and `outbox` (the service's, which outlives the transaction) delivers them after the
  /// commit.
  SqlTransaction(PostgresConnectionGuard guard, std::string database, const Outbox& outbox) noexcept;
  SqlTransaction(const SqlTransaction&)            = delete;
  SqlTransaction& operator=(const SqlTransaction&) = delete;
  /// Rolls back a transaction that began and didn't end.
  ~SqlTransaction() noexcept override;

  /// BEGIN, then SET LOCAL lock_timeout: each statement of the transaction waits at most `lockTimeout`
  /// for a lock, and a request that can't get its row answers Unavailable instead of queueing. Rolled
  /// back when the second fails.
  std::optional<Failure> begin(std::chrono::milliseconds lockTimeout) noexcept;
  /// COMMIT; rolled back when it fails. Once committed, the at-least-once calls the transaction wrote are
  /// delivered (Outbox::deliverAfterCommit) before it returns; their verdicts aren't its failure.
  std::optional<Failure> commit() noexcept;
  /// ROLLBACK (its own failure aside: the transaction is over either way), the calls it wrote with it.
  void rollback() noexcept;

  /// `client`'s calls at least once (its generated <Service><Server>AtLeastOnce): each endpoint as the
  /// client has it, taking the same request, written in this transaction instead of sent. With an
  /// `orderingKey`, the calls of that key are delivered in the order they were written (billing: the
  /// payment's uuid). The call names the client and never carries its settings: auth is applied when it
  /// is sent.
  template<typename Client>
  typename Client::AtLeastOnce atLeastOnce(const Client& client, std::optional<std::string> orderingKey = std::nullopt) noexcept;
  /// The same for a RabbitMQ connection: its publishes, written in this transaction.
  RmqAtLeastOnce atLeastOnce(const RmqClient& rmq, std::optional<std::string> orderingKey = std::nullopt) noexcept;

  /// Writes an at-least-once call in boxpp_outbox, delivered after the commit. Only inside a transaction
  /// begun with the service's Outbox: anything else is a programming error (boxpp::fatal).
  std::optional<Failure> writeCall(const NewOutboxCallData& call) noexcept override;

  /// One raw statement with no result (an advisory lock), guarded.
  std::optional<Failure> execute(const std::string& sql) noexcept;

  /// `work` (sqlpp11 statements on connection()), what it throws as its Failure.
  std::optional<Failure> guarded(const std::function<std::optional<Failure>()>& work) const noexcept;
  /// The same for work with a value: its Outcome, or the Failure for what it threw.
  template<typename T, typename Work>
  Outcome<T> run(const Work& work) const noexcept;

  /// The borrowed connection. Statements on it run inside run() or guarded().
  sqlpp::postgresql::connection& connection() noexcept;

  /// The database, as failures name it ("postgres 'billing'").
  const std::string& database() const noexcept;

  /// A dead transaction (a deadlock, a serialization failure, a lock timeout): retried whole, it may
  /// pass. sqlpp11 reports their SQLSTATEs only in PostgreSQL's message text.
  static bool retryable(const std::string& message) noexcept;

private:
  PostgresConnectionGuard guard_;
  std::string database_;
  const Outbox* outbox_ = nullptr;    // delivers the calls written after the commit; none: no at-least-once calls
  bool open_            = false;      // BEGIN ran, COMMIT or ROLLBACK not yet
  std::vector<std::int64_t> written_; // the at-least-once calls written since BEGIN
};

} // namespace boxpp

#include <boxpp/service/databases/SqlTransaction.tpp>
