#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/Outcome.hpp>
#include <boxpp/service/databases/PostgresConnectionGuard.hpp>
#include <boxpp/service/outbox/OutboxDelivery.hpp>
#include <boxpp/service/outbox/OutboxSender.hpp>
#include <settings/OutboxSettings.hpp>

namespace boxpp
{

class BaseService;
class SqlTransaction;

/// A service's at-least-once calls (docs/proposals/OUTBOX.md): `tx.atLeastOnce(client).<endpoint>(…)`
/// writes a call in the transaction's boxpp_outbox instead of sending it; this delivers it. The written
/// class holds one, built in its constructor, and its storage begins every transaction with it
/// (SqlTransaction(guard, database, outbox)), so a commit delivers the calls the transaction wrote, right
/// away, on the request's thread (deliverAfterCommit). What that doesn't deliver, the retry job sends
/// again: boxpp's own job (no `chron/` key), registered on the service's chron scheduler every
/// settings.interval, `runOnStart`. A refusal runs the service's BaseService::onRefused in the
/// transaction that records it.
///
///   outbox_(*this, "postgres 'billing'", [this] { return billingPostgres().acquireConnection(); },
///            serviceSettings().outbox(), {&ledgerAdminDelivery_})
class Outbox
{
public:
  /// Lends a connection of the database whose boxpp_outbox holds the calls: empty when it isn't connected.
  using Lender = std::function<std::optional<PostgresConnectionGuard>()>;

  /// The calls of `service` in the database `lend` borrows from (`database` names it in failures:
  /// "postgres 'billing'"), sent through `senders` (one per client the service calls at least once; each
  /// RabbitMQ connection's publishes have theirs already), which outlive the outbox. Registers the retry
  /// job on the service's chron scheduler: built in the written class's constructor, before start().
  Outbox(BaseService& service, std::string database, Lender lend, const OutboxSettings& settings, const std::vector<const OutboxSender*>& senders) noexcept;
  Outbox(const Outbox&)            = delete;
  Outbox& operator=(const Outbox&) = delete;
  ~Outbox() noexcept               = default;

  /// Right after `sql` committed, on its thread and its connection: delivers the calls `ids` it wrote,
  /// in order, each in its own transaction (SqlTransaction::commit calls it).
  void deliverAfterCommit(SqlTransaction& sql, const std::vector<std::int64_t>& ids) const noexcept;

  /// One run of the retry job, on a borrowed connection: how many calls it delivered, or why it couldn't
  /// read them.
  Outcome<std::uint32_t> deliverDue() const noexcept;

private:
  /// The service's onRefused, inside `sql`'s transaction.
  OutboxDelivery::RefusalHook refusalHookIn(SqlTransaction& sql) const noexcept;

  BaseService& service_;
  const std::string database_;
  const Lender lend_;
  std::vector<std::unique_ptr<OutboxSender>> rmqSenders_;
  OutboxDelivery delivery_;
};

} // namespace boxpp
