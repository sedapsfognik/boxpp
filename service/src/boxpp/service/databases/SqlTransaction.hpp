#pragma once

// boxpp::SqlTransaction — one unit of work on a PostgreSQL connection borrowed from a pool
// (lentConnection(), LentConnection.hpp), and the one place a storage catches sqlpp11, which throws.
//
//   boxpp::StorageResult<boxpp::PostgresConnectionGuard> lent = boxpp::lentConnection("postgres 'billing'", lend);
//   if (!lent.value) { return boxpp::StorageResult<T>::ofError(boxpp::errorOf(lent)); }
//   boxpp::SqlTransaction sql(std::move(*lent.value), "postgres 'billing'");
//   if (const boxpp::StorageResult<void> begun = sql.begin(std::chrono::seconds(2)); !begun.ok()) { return …fail(errorOf(begun)); }
//   boxpp::StorageResult<T> stored = work(sql);     // queries through sql.run() / sql.guarded()
//   if (!stored.ok()) { sql.rollback(); return stored; }
//   if (const boxpp::StorageResult<void> committed = sql.commit(); !committed.ok()) { return …fail(errorOf(committed)); }
//
// Without begin() it is a connection for several reads, outside a transaction: SqlTransaction::outside()
// lends the connection, answers Unavailable when there is none and runs the work on it. A transaction that
// began and neither committed nor rolled back is rolled back when the SqlTransaction goes, and the
// connection goes back to its pool.
//
// Every call answers a boxpp::StorageResult. What sqlpp11 throws becomes its StorageError, naming
// the database (boxpp::postgresError): Unavailable for a broken connection or a lock timeout, Retryable
// for a dead transaction the caller may retry whole (a deadlock, a serialization failure), Duplicate
// for a unique violation, Rejected for any other refused statement.
//
// At-least-once calls (docs/proposals/OUTBOX.md) are written in the transaction, in boxpp_outbox:
// `sql.atLeastOnce(client).<endpoint>(…)`, the same call as the client's, writes instead of sending, and
// commits or rolls back with the business rows. The calls are kept until commit(), which writes them all in
// one statement just before COMMIT (one round trip, however many calls). A SqlTransaction begun with the service's Outbox
// delivers the calls it wrote right after its commit, on this thread, as it holds them (they are its own
// for the outbox's lease: no claim, no read): it gives the connection back to its pool while it sends
// them (a commit that delivered calls leaves the SqlTransaction without a connection: nothing runs on it
// after that), and records their verdicts on a connection it borrows for that. A call written behind a
// pending one of its ordering key isn't sent here: the Outbox's retry job sends it in order, and sends
// again what this didn't deliver.

#include "generated/cpp/boxpp/NewOutboxCallData.hpp"
#include "generated/cpp/boxpp/ServiceError.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/outbox/OutboxWriter.hpp>
#include <boxpp/service/outbox/RmqAtLeastOnce.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/postgres/PostgresConnectionGuard.hpp>

#include <string_view>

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

  /// `work` (a lambda taking SqlTransaction& and answering StorageResult<T>) on a connection `lend` lends,
  /// never begun: reads and single statements outside a transaction. Unavailable when `lend` lends none
  /// (lentConnection()); the connection goes back to its pool when it returns.
  template<typename T, typename Work>
  static StorageResult<T> outside(const PostgresConnectionGuard::Lender& lend, std::string_view database, const Work& work) noexcept;

  /// BEGIN, then SET LOCAL lock_timeout: each statement of the transaction waits at most `lockTimeout`
  /// for a lock, and a request that can't get its row answers Unavailable instead of queueing. Rolled
  /// back when the second fails.
  StorageResult<void> begin(std::chrono::milliseconds lockTimeout) noexcept;
  /// The at-least-once calls made since BEGIN written in one statement (Outbox::write), then COMMIT; rolled
  /// back when either fails, the write's failure its own. Once committed, the at-least-once calls are
  /// delivered (Outbox::deliverAfterCommit) before it returns, but those held back behind an older call of
  /// their key, the connection given back meanwhile (release()); their verdicts aren't its failure.
  StorageResult<void> commit() noexcept;

  /// Gives the connection back to its pool now, outside a transaction: anything that would run on it
  /// afterwards is a programming error (boxpp::fatal).
  void release() noexcept;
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

  /// Keeps an at-least-once call for commit(), which writes it in boxpp_outbox with the transaction's other
  /// calls and delivers it after COMMIT; never fails (a failed write fails the commit). Only inside a
  /// transaction begun with the service's Outbox: anything else is a programming error (boxpp::fatal).
  std::optional<ServiceError> writeCall(const NewOutboxCallData& call) noexcept override;

  /// One raw statement with no result (an advisory lock), guarded.
  StorageResult<void> execute(const std::string& sql) noexcept;

  /// `work` (sqlpp11 statements on connection()), what it throws as its StorageError.
  StorageResult<void> guarded(const std::function<StorageResult<void>()>& work) const noexcept;
  /// The same for work with a value (a lambda answering StorageResult<T>): its answer, or the failure
  /// for what it threw.
  template<typename T, typename Work>
  StorageResult<T> run(const Work& work) const noexcept;

  /// The borrowed connection. Statements on it run inside run() or guarded(). After release(), a
  /// programming error (boxpp::fatal).
  sqlpp::postgresql::connection& connection() noexcept;

  /// The database, as failures name it ("postgres 'billing'").
  const std::string& database() const noexcept;

private:
  std::optional<PostgresConnectionGuard> guard_; // std::nullopt once release() gave it back
  std::string database_;
  const Outbox* outbox_ = nullptr;         // delivers the calls written after the commit; none: no at-least-once calls
  bool open_            = false;           // BEGIN ran, COMMIT or ROLLBACK not yet
  std::vector<NewOutboxCallData> toWrite_; // the at-least-once calls made since BEGIN, written just before COMMIT
};

} // namespace boxpp

#include <boxpp/service/databases/SqlTransaction.tpp>
