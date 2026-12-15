#include "billing/storage/Outboxes.hpp"

#include "billing/core/Failures.hpp"
#include "billing/storage/Columns.hpp"
#include "billing/storage/Run.hpp"
#include "db/billing.h"
#include "generated/cpp/enums/LedgerCallConversions.hpp"
#include "generated/cpp/enums/OutboxStatusConversions.hpp"
#include "generated/cpp/models/storage/EventOutboxDataValidator.hpp"
#include "generated/cpp/models/storage/LedgerPostingDataValidator.hpp"

#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

// `auto` in this file names only sqlpp11's types.

namespace billing::storage
{

namespace
{

template<typename Strong, typename Field>
std::optional<Strong> optionalText(const Field& field)
{
  return field.is_null() ? std::nullopt : strongFromColumn<Strong>(std::string(field.value()));
}

template<typename Row>
Outcome<LedgerPostingData> postingOf(const Row& row)
{
  const std::optional<billing_api::OutboxRowId> id       = strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
  const boxpp::ValueResult<boxpp::Uuid> uuid             = boxpp::Uuid::create(std::string(row.transactionUuid.value()));
  const std::optional<billing_api::LedgerCall> call      = boxpp::fromString<billing_api::LedgerCall>(std::string(row.call.value()));
  const std::optional<billing_api::ProviderPayload> body = strongFromColumn<billing_api::ProviderPayload>(std::string(row.body.value()));
  const std::optional<billing_api::OutboxStatus> status  = boxpp::fromString<billing_api::OutboxStatus>(std::string(row.status.value()));
  const std::optional<billing_api::Attempts> attempts    = strongFromColumn<billing_api::Attempts>(static_cast<std::uint32_t>(row.attempts.value()));
  const std::optional<billing_api::ErrorText> lastError  = optionalText<billing_api::ErrorText>(row.lastError);
  const std::optional<std::chrono::system_clock::time_point> postedAt =
    row.postedAt.is_null() ? std::nullopt : std::optional<std::chrono::system_clock::time_point>(row.postedAt.value());
  if (!id || !uuid.value || !call || !body || !status || !attempts)
  {
    return Outcome<LedgerPostingData>::fail(internal("ledger_posting row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<LedgerPostingData> made = LedgerPostingDataValidator::create(LedgerPostingData::Fields{
    .id               = *id,
    .transaction_uuid = *uuid.value,
    .call             = *call,
    .body             = *body,
    .status           = *status,
    .attempts         = *attempts,
    .last_error       = lastError,
    .created_at       = row.createdAt.value(),
    .posted_at        = postedAt,
  });
  if (!made.model)
  {
    return Outcome<LedgerPostingData>::fail(internal("ledger_posting row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return Outcome<LedgerPostingData>::of(*made.model);
}

template<typename Row>
Outcome<EventOutboxData> eventOf(const Row& row)
{
  const std::optional<billing_api::OutboxRowId> id       = strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
  const std::optional<billing_api::ExternalRefId> key    = strongFromColumn<billing_api::ExternalRefId>(std::string(row.routingKey.value()));
  const std::optional<billing_api::ProviderPayload> body = strongFromColumn<billing_api::ProviderPayload>(std::string(row.payload.value()));
  const std::optional<billing_api::OutboxStatus> status  = boxpp::fromString<billing_api::OutboxStatus>(std::string(row.status.value()));
  const std::optional<billing_api::Attempts> attempts    = strongFromColumn<billing_api::Attempts>(static_cast<std::uint32_t>(row.attempts.value()));
  if (!id || !key || !body || !status || !attempts)
  {
    return Outcome<EventOutboxData>::fail(internal("event_outbox row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<EventOutboxData> made = EventOutboxDataValidator::create(EventOutboxData::Fields{
    .id          = *id,
    .routing_key = *key,
    .payload     = *body,
    .status      = *status,
    .attempts    = *attempts,
    .last_error  = optionalText<billing_api::ErrorText>(row.lastError),
    .created_at  = row.createdAt.value(),
  });
  if (!made.model)
  {
    return Outcome<EventOutboxData>::fail(internal("event_outbox row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return Outcome<EventOutboxData>::of(*made.model);
}

sqlpp::value_or_null_t<sqlpp::text> errorColumn(const std::optional<std::string>& error) noexcept
{
  return error ? sqlpp::value_or_null(std::string(boxpp::slice(*error, 0, 8000))) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null);
}

} // namespace

Outcome<billing_api::OutboxRowId> addLedgerPosting(BillingTx& tx, const NewLedgerPostingData& posting) noexcept
{
  return run<billing_api::OutboxRowId>(tx,
                                       [&tx, &posting]()
                                       {
                                         const db::billing::LedgerPosting table{};
                                         auto inserted = tx.connection()(sqlpp::postgresql::insert_into(table)
                                                                           .set(table.transactionUuid = posting.transaction_uuid().value(),
                                                                                table.call            = billing_api::toStringStd(posting.call()),
                                                                                table.body            = posting.body().value(),
                                                                                table.status = billing_api::toStringStd(billing_api::OutboxStatus::Pending))
                                                                           .returning(table.id));
                                         for (const auto& row : inserted)
                                         {
                                           const std::optional<billing_api::OutboxRowId> id =
                                             strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
                                           if (id)
                                           {
                                             return Outcome<billing_api::OutboxRowId>::of(*id);
                                           }
                                         }
                                         return Outcome<billing_api::OutboxRowId>::fail(internal("ledger_posting insert returned no id"));
                                       });
}

Outcome<std::optional<LedgerPostingData>> ledgerPostingLocked(BillingTx& tx, const billing_api::OutboxRowId& id) noexcept
{
  return run<std::optional<LedgerPostingData>>(tx,
                                               [&tx, &id]()
                                               {
                                                 const db::billing::LedgerPosting table{};
                                                 auto result =
                                                   tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == id.value()).for_update());
                                                 for (const auto& row : result)
                                                 {
                                                   Outcome<LedgerPostingData> posting = postingOf(row);
                                                   if (!posting.ok())
                                                   {
                                                     return Outcome<std::optional<LedgerPostingData>>::fail(*posting.failure);
                                                   }
                                                   return Outcome<std::optional<LedgerPostingData>>::of(std::move(*posting.value));
                                                 }
                                                 return Outcome<std::optional<LedgerPostingData>>::of(std::nullopt);
                                               });
}

Outcome<std::vector<LedgerPostingData>> pendingLedgerPostings(BillingTx& tx, std::uint32_t limit) noexcept
{
  return run<std::vector<LedgerPostingData>>(
    tx,
    [&tx, limit]()
    {
      // sqlpp11 has FOR UPDATE but not SKIP LOCKED: the ids come from raw SQL, the rows from sqlpp11.
      const db::billing::LedgerPosting table{};
      auto ids = tx.connection()(sqlpp::custom_query(sqlpp::verbatim("SELECT id FROM ledger_posting WHERE status = 'Pending' ORDER BY id LIMIT " +
                                                                     std::to_string(limit) + " FOR UPDATE SKIP LOCKED"))
                                   .with_result_type_of(sqlpp::select(table.id).from(table).unconditionally()));
      std::vector<std::int64_t> locked;
      for (const auto& row : ids)
      {
        locked.push_back(row.id.value());
      }
      std::vector<LedgerPostingData> postings;
      if (locked.empty())
      {
        return Outcome<std::vector<LedgerPostingData>>::of(std::move(postings));
      }
      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id.in(sqlpp::value_list(locked))).order_by(table.id.asc()));
      for (const auto& row : result)
      {
        Outcome<LedgerPostingData> posting = postingOf(row);
        if (!posting.ok())
        {
          return Outcome<std::vector<LedgerPostingData>>::fail(*posting.failure);
        }
        postings.push_back(std::move(*posting.value));
      }
      return Outcome<std::vector<LedgerPostingData>>::of(std::move(postings));
    });
}

std::optional<BillingFailure>
markLedgerPosting(BillingTx& tx, const billing_api::OutboxRowId& id, billing_api::OutboxStatus status, const std::optional<std::string>& error) noexcept
{
  return tx.guarded(
    [&tx, &id, status, &error]() -> std::optional<BillingFailure>
    {
      const db::billing::LedgerPosting table{};
      if (status == billing_api::OutboxStatus::Pending)
      {
        tx.connection()(sqlpp::update(table).set(table.attempts = table.attempts + 1, table.lastError = errorColumn(error)).where(table.id == id.value()));
        return std::nullopt;
      }
      tx.connection()(sqlpp::update(table)
                        .set(table.status    = billing_api::toStringStd(status),
                             table.attempts  = table.attempts + 1,
                             table.lastError = errorColumn(error),
                             table.postedAt  = std::chrono::system_clock::now())
                        .where(table.id == id.value()));
      return std::nullopt;
    });
}

Outcome<std::vector<billing_api::OutboxRowId>> pendingLedgerPostingIds(BillingTx& tx, const boxpp::Uuid& transactionUuid) noexcept
{
  return run<std::vector<billing_api::OutboxRowId>>(
    tx,
    [&tx, &transactionUuid]()
    {
      const db::billing::LedgerPosting table{};
      auto result = tx.connection()(
        sqlpp::select(table.id)
          .from(table)
          .where(table.transactionUuid == transactionUuid.value() && table.status == billing_api::toStringStd(billing_api::OutboxStatus::Pending))
          .order_by(table.id.asc()));
      std::vector<billing_api::OutboxRowId> ids;
      for (const auto& row : result)
      {
        const std::optional<billing_api::OutboxRowId> id = strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
        if (id)
        {
          ids.push_back(*id);
        }
      }
      return Outcome<std::vector<billing_api::OutboxRowId>>::of(std::move(ids));
    });
}

Outcome<billing_api::OutboxRowId> addEvent(BillingTx& tx, const NewEventOutboxData& event) noexcept
{
  return run<billing_api::OutboxRowId>(tx,
                                       [&tx, &event]()
                                       {
                                         const db::billing::EventOutbox table{};
                                         auto inserted = tx.connection()(sqlpp::postgresql::insert_into(table)
                                                                           .set(table.routingKey = event.routing_key().value(),
                                                                                table.payload    = event.payload().value(),
                                                                                table.status     = billing_api::toStringStd(billing_api::OutboxStatus::Pending))
                                                                           .returning(table.id));
                                         for (const auto& row : inserted)
                                         {
                                           const std::optional<billing_api::OutboxRowId> id =
                                             strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
                                           if (id)
                                           {
                                             return Outcome<billing_api::OutboxRowId>::of(*id);
                                           }
                                         }
                                         return Outcome<billing_api::OutboxRowId>::fail(internal("event_outbox insert returned no id"));
                                       });
}

Outcome<std::vector<EventOutboxData>> pendingEvents(BillingTx& tx, std::uint32_t limit) noexcept
{
  return run<std::vector<EventOutboxData>>(
    tx,
    [&tx, limit]()
    {
      const db::billing::EventOutbox table{};
      auto ids = tx.connection()(sqlpp::custom_query(sqlpp::verbatim("SELECT id FROM event_outbox WHERE status = 'Pending' ORDER BY id LIMIT " +
                                                                     std::to_string(limit) + " FOR UPDATE SKIP LOCKED"))
                                   .with_result_type_of(sqlpp::select(table.id).from(table).unconditionally()));
      std::vector<std::int64_t> locked;
      for (const auto& row : ids)
      {
        locked.push_back(row.id.value());
      }
      std::vector<EventOutboxData> events;
      if (locked.empty())
      {
        return Outcome<std::vector<EventOutboxData>>::of(std::move(events));
      }
      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id.in(sqlpp::value_list(locked))).order_by(table.id.asc()));
      for (const auto& row : result)
      {
        Outcome<EventOutboxData> event = eventOf(row);
        if (!event.ok())
        {
          return Outcome<std::vector<EventOutboxData>>::fail(*event.failure);
        }
        events.push_back(std::move(*event.value));
      }
      return Outcome<std::vector<EventOutboxData>>::of(std::move(events));
    });
}

std::optional<BillingFailure>
markEvent(BillingTx& tx, const billing_api::OutboxRowId& id, billing_api::OutboxStatus status, const std::optional<std::string>& error) noexcept
{
  return tx.guarded(
    [&tx, &id, status, &error]() -> std::optional<BillingFailure>
    {
      const db::billing::EventOutbox table{};
      tx.connection()(sqlpp::update(table)
                        .set(table.status = billing_api::toStringStd(status), table.attempts = table.attempts + 1, table.lastError = errorColumn(error))
                        .where(table.id == id.value()));
      return std::nullopt;
    });
}

} // namespace billing::storage
