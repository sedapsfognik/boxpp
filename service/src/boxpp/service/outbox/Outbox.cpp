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

void Outbox::deliverAfterCommit(SqlTransaction& sql, const std::vector<std::int64_t>& ids) const noexcept
{
  PostgresOutboxStore store(sql);
  const OutboxDelivery::RefusalHook onRefused = refusalHookIn(sql);
  for (const std::int64_t id : ids)
  {
    delivery_.deliver(store, id, onRefused);
  }
}

ServiceResult<std::uint32_t> Outbox::deliverDue() const noexcept
{
  StorageResult<PostgresConnectionGuard> lent = lentConnection(database_, lend_);
  if (!lent.value)
  {
    return ServiceResult<std::uint32_t>::ofError(asServiceError(errorOf(lent)));
  }

  SqlTransaction sql(std::move(*lent.value), database_, *this);
  PostgresOutboxStore store(sql);
  return delivery_.deliverDue(store, refusalHookIn(sql));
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
