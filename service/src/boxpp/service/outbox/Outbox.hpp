#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/outbox/OutboxDelivery.hpp>
#include <boxpp/service/outbox/OutboxSender.hpp>
#include <boxpp/service/outbox/OutboxStore.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/postgres/PostgresConnectionGuard.hpp>
#include <settings/OutboxSettings.hpp>

namespace boxpp
{

class BaseService;
class SqlTransaction;

/// A service's at-least-once calls (docs/proposals/OUTBOX.md): the transactional outbox, dispatched after
/// the commit, with a polling relay. `tx.atLeastOnce(client).<endpoint>(…)` writes a call in the
/// transaction's boxpp_outbox instead of sending it (write()); this delivers it. The written class holds
/// one, built in its constructor, and its storage begins every transaction with it
/// (SqlTransaction(guard, database, outbox)), so a commit sends the calls the transaction wrote, as they
/// are, right away, on the request's thread (deliverAfterCommit), holding no connection while it sends
/// them. What that doesn't deliver, the retry job sends: boxpp's own job (no `chron/` key), registered on
/// the service's chron scheduler every settings.interval, `runOnStart`. A refusal runs the service's
/// BaseService::onRefused in the transaction that records it.
///
///   outbox_(*this, "postgres 'billing'", [this] { return getBillingPostgres().acquireConnection(); },
///            settings().outbox(), {&ledgerAdminDelivery_})
class Outbox
{
public:
  /// The calls of `service` in the database `lend` borrows from (`database` names it in failures:
  /// "postgres 'billing'"), sent through `senders` (one per client the service calls at least once; each
  /// RabbitMQ connection's publishes have theirs already), which outlive the outbox. Registers the retry
  /// job on the service's chron scheduler: built in the written class's constructor, before start().
  Outbox(BaseService& service,
         std::string database,
         PostgresConnectionGuard::Lender lend,
         const OutboxSettings& settings,
         const std::vector<const OutboxSender*>& senders) noexcept;
  Outbox(const Outbox&)            = delete;
  Outbox& operator=(const Outbox&) = delete;
  ~Outbox() noexcept               = default;

  /// Writes a transaction's `calls` in `sql`'s open transaction, in one statement, just before its COMMIT
  /// (OutboxStore::add, the settings' lease): each call, and whether an older pending call of its ordering key
  /// holds it back. SqlTransaction::commit calls it.
  StorageResult<std::vector<OutboxStore::Written>> write(SqlTransaction& sql, const std::vector<NewOutboxCallData>& calls) const noexcept;

  /// Right after `sql` committed, on its thread: gives its connection back to its pool
  /// (SqlTransaction::release), then sends `calls`, the ones it wrote that nothing holds back, as they are
  /// (no claim: they are its own for the lease), and records their verdicts (deliverCalls).
  /// SqlTransaction::commit calls it.
  void deliverAfterCommit(SqlTransaction& sql, const std::vector<OutboxCallData>& calls) const noexcept;

  /// One run of the retry job: claims the due calls on a borrowed connection, which goes back before they
  /// are sent (deliverCalls), and again while a claim delivers some (a key's next call is due once the one
  /// before it is delivered). How many calls it delivered, or why it couldn't claim them.
  ServiceResult<std::uint32_t> deliverDue() const noexcept;

private:
  /// Sends `calls` with no connection held, then records their verdicts on a borrowed one, and each
  /// refusal in a transaction of its own (the service's onRefused runs in it). How many were delivered.
  std::uint32_t deliverCalls(const std::vector<OutboxCallData>& calls) const noexcept;

  /// One claim of the retry job on a borrowed connection, given back before the calls are sent
  /// (deliverCalls): how many were delivered, or why they couldn't be claimed.
  ServiceResult<std::uint32_t> deliverDueOnce() const noexcept;

  /// The verdicts but refusals recorded on a borrowed connection (OutboxDelivery::recordVerdicts), given
  /// back before it returns: the refusals. None when no connection could be borrowed (logged: the calls
  /// are due when their lease ends).
  std::vector<OutboxDelivery::Attempt> recordVerdicts(const std::vector<OutboxDelivery::Attempt>& attempts) const noexcept;

  /// The service's onRefused, inside `sql`'s transaction.
  OutboxDelivery::RefusalHook refusalHookIn(SqlTransaction& sql) const noexcept;

  BaseService& service_;
  const std::string database_;
  const PostgresConnectionGuard::Lender lend_; // the database whose boxpp_outbox holds the calls
  std::vector<std::unique_ptr<OutboxSender>> rmqSenders_;
  OutboxDelivery delivery_;
};

} // namespace boxpp
