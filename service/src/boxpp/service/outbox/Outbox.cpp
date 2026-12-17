#include <utility>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/chron/ChronResult.hpp>
#include <boxpp/service/chron/ChronSchedule.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/outbox/Outbox.hpp>
#include <boxpp/service/outbox/PostgresOutboxStore.hpp>
#include <boxpp/service/outbox/RmqOutboxSender.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/LentConnection.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

// A sender for each RabbitMQ connection the service declares: its at-least-once publishes need no
// sender of the service's own.
std::vector<std::unique_ptr<OutboxSender>> rmqSendersOf(const BaseService& service) noexcept
{
  std::vector<std::unique_ptr<OutboxSender>> senders;
  for (const std::string& connection : service.rmqConnectionNames())
  {
    senders.push_back(std::make_unique<RmqOutboxSender>(service, connection));
  }

  return senders;
}

std::vector<const OutboxSender*> everySender(const std::vector<const OutboxSender*>& given, const std::vector<std::unique_ptr<OutboxSender>>& rmq) noexcept
{
  std::vector<const OutboxSender*> senders = given;
  for (const std::unique_ptr<OutboxSender>& sender : rmq)
  {
    senders.push_back(sender.get());
  }

  return senders;
}

} // namespace

Outbox::Outbox(BaseService& service,
               std::string database,
               PostgresConnectionGuard::Lender lend,
               const OutboxSettings& settings,
               const std::vector<const OutboxSender*>& senders) noexcept
  : service_(service)
  , database_(std::move(database))
  , lend_(std::move(lend))
  , rmqSenders_(rmqSendersOf(service))
  , delivery_(settings, everySender(senders, rmqSenders_))
{
  const ChronSchedule schedule{
    .type       = ChronSchedule::Type::Interval,
    .interval   = settings.interval(),
    .cron       = {},
    .runOnStart = true,
  };
  service.getChronScheduler().addJob("boxpp_outbox",
                                     schedule,
                                     [this]() -> ChronResult
                                     {
                                       const ServiceResult<std::uint32_t> delivered = deliverDue();
                                       if (!delivered.value)
                                       {
                                         return ChronResult::error(errorText(delivered.error.value_or(internal("no outcome"))));
                                       }

                                       if (*delivered.value > 0)
                                       {
                                         spdlog::info("[outbox] {} call(s) delivered", *delivered.value);
                                       }

                                       return ChronResult::ok();
                                     });
}

StorageResult<OutboxStore::Written> Outbox::write(SqlTransaction& sql, const NewOutboxCallData& call, const std::optional<bool> held) const noexcept
{
  PostgresOutboxStore store(sql);
  return store.add(call, delivery_.settings().lease(), held);
}

void Outbox::deliverAfterCommit(SqlTransaction& sql, const std::vector<OutboxCallData>& calls) const noexcept
{
  sql.release();
  deliverCalls(calls);
}

ServiceResult<std::uint32_t> Outbox::deliverDue() const noexcept
{
  std::uint32_t delivered = 0;
  while (true)
  {
    const ServiceResult<std::uint32_t> run = deliverDueOnce();
    if (!run.ok() || !run.value)
    {
      return delivered > 0 ? ServiceResult<std::uint32_t>::of(delivered) : run;
    }

    if (*run.value == 0)
    {
      return ServiceResult<std::uint32_t>::of(delivered);
    }

    delivered += *run.value;
  }
}

ServiceResult<std::uint32_t> Outbox::deliverDueOnce() const noexcept
{
  StorageResult<PostgresConnectionGuard> lent = lentConnection(database_, lend_);
  if (!lent.value)
  {
    return ServiceResult<std::uint32_t>::ofError(asServiceError(errorOf(lent)));
  }

  SqlTransaction sql(std::move(*lent.value), database_);
  PostgresOutboxStore store(sql);
  const StorageResult<std::vector<OutboxCallData>> claimed = delivery_.claimDue(store);
  const std::vector<OutboxCallData>* const calls           = valueOf(claimed);
  if (!calls)
  {
    return ServiceResult<std::uint32_t>::ofError(asServiceError(errorOf(claimed)));
  }

  sql.release();
  return ServiceResult<std::uint32_t>::of(deliverCalls(*calls));
}

std::uint32_t Outbox::deliverCalls(const std::vector<OutboxCallData>& calls) const noexcept
{
  if (calls.empty())
  {
    return 0;
  }

  // No connection is held while the calls are sent: the next one is borrowed for their verdicts.
  const std::vector<OutboxDelivery::Attempt> attempts = delivery_.send(calls);
  const std::vector<OutboxDelivery::Attempt> refusals = recordVerdicts(attempts);

  // Each refusal in a transaction of its own, begun with the outbox: the service's onRefused may write
  // calls, which its commit delivers.
  for (const OutboxDelivery::Attempt& refusal : refusals)
  {
    StorageResult<PostgresConnectionGuard> lent = lentConnection(database_, lend_);
    if (!lent.value)
    {
      spdlog::error("[outbox] call {}'s refusal wasn't recorded (sent again after its lease): {}", refusal.call.id(), errorOf(lent).message());
      continue;
    }

    SqlTransaction sql(std::move(*lent.value), database_, *this);
    PostgresOutboxStore store(sql);
    delivery_.recordRefusal(store, refusal, refusalHookIn(sql));
  }

  return OutboxDelivery::deliveredIn(attempts);
}

std::vector<OutboxDelivery::Attempt> Outbox::recordVerdicts(const std::vector<OutboxDelivery::Attempt>& attempts) const noexcept
{
  StorageResult<PostgresConnectionGuard> lent = lentConnection(database_, lend_);
  if (!lent.value)
  {
    spdlog::error("[outbox] the verdicts of {} call(s) weren't recorded (sent again after their lease): {}", attempts.size(), errorOf(lent).message());
    return {};
  }

  SqlTransaction sql(std::move(*lent.value), database_);
  PostgresOutboxStore store(sql);
  return delivery_.recordVerdicts(store, attempts);
}

OutboxDelivery::RefusalHook Outbox::refusalHookIn(SqlTransaction& sql) const noexcept
{
  BaseService& service = service_;
  return [&service, &sql](const OutboxCallData& call, const Delivery& refusal)
  {
    return service.onRefused(sql, call, refusal);
  };
}

} // namespace boxpp
