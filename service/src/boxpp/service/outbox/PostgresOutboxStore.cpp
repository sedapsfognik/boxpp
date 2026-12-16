#include "enums/OutboxStatusConversions.hpp"
#include "generated/cpp/boxpp/OutboxCallDataValidator.hpp"

#include <memory>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/outbox/PostgresOutboxStore.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <sqlpp11/postgresql/connection.h>

#include <libpq-fe.h>

namespace boxpp
{

namespace
{

// A pending call that is the oldest pending one of its ordering key (or has none): nothing holds it back.
constexpr const char* kFirstOfItsKey =
  "(o.ordering_key IS NULL OR NOT EXISTS (SELECT 1 FROM boxpp_outbox e WHERE e.ordering_key = o.ordering_key "
  "AND e.status = 'Pending' AND e.id < o.id))";

// What a failed statement is, by its SQLSTATE (PostgreSQL's error code): the faults guardedPostgres gives
// sqlpp11's exceptions.
StorageFault faultOfState(const std::string& state) noexcept
{
  if (state == "23505") // unique_violation
  {
    return StorageFault::Duplicate;
  }

  if (state == "40P01" || state == "40001") // deadlock_detected, serialization_failure: retried whole, it may pass
  {
    return StorageFault::Retryable;
  }

  return state == "55P03" ? StorageFault::Failed : StorageFault::Rejected; // lock_not_available: the row stayed busy
}

std::optional<std::string> columnAt(const std::vector<std::optional<std::string>>& row, const std::uint64_t index) noexcept
{
  const std::optional<std::string>* const column = elementAt(row, index);
  return column ? *column : std::nullopt;
}

} // namespace

PostgresOutboxStore::PostgresOutboxStore(SqlTransaction& sql) noexcept : sql_(sql)
{
}

StorageResult<void> PostgresOutboxStore::begin(const std::chrono::milliseconds lockTimeout) noexcept
{
  return sql_.begin(lockTimeout);
}

StorageResult<void> PostgresOutboxStore::commit() noexcept
{
  return sql_.commit();
}

void PostgresOutboxStore::rollback() noexcept
{
  sql_.rollback();
}

StorageResult<std::int64_t> PostgresOutboxStore::add(const NewOutboxCallData& call) noexcept
{
  const StorageResult<std::vector<Row>> inserted =
    query("INSERT INTO boxpp_outbox (client, endpoint, request, ordering_key) VALUES ($1, $2, $3, $4) RETURNING id",
          {call.client(), call.endpoint(), call.request(), call.ordering_key()});
  const std::vector<Row>* const rows = valueOf(inserted);
  if (!rows)
  {
    return StorageResult<std::int64_t>::fail(failureOf(inserted));
  }

  const Row* const row                     = firstOf(*rows);
  const std::optional<std::string> id      = row ? columnAt(*row, 0) : std::nullopt;
  const std::optional<std::int64_t> number = id ? detail::numberFromText<std::int64_t>(*id) : std::nullopt;
  if (!number)
  {
    return StorageResult<std::int64_t>::fail(StorageFault::Corrupt, sql_.database() + ": boxpp_outbox insert returned no id");
  }

  return StorageResult<std::int64_t>::of(*number);
}

StorageResult<std::vector<std::int64_t>> PostgresOutboxStore::dueCalls(const std::uint32_t limit) noexcept
{
  const StorageResult<std::vector<Row>> due = query(
    std::string("SELECT o.id FROM boxpp_outbox o WHERE o.status = 'Pending' AND o.next_attempt_at <= now() AND ") + kFirstOfItsKey + " ORDER BY o.id LIMIT $1",
    {std::to_string(limit)});
  const std::vector<Row>* const rows = valueOf(due);
  if (!rows)
  {
    return StorageResult<std::vector<std::int64_t>>::fail(failureOf(due));
  }

  std::vector<std::int64_t> ids;
  for (const Row& row : *rows)
  {
    const std::optional<std::string> id      = columnAt(row, 0);
    const std::optional<std::int64_t> number = id ? detail::numberFromText<std::int64_t>(*id) : std::nullopt;
    if (number)
    {
      ids.push_back(*number);
    }
  }

  return StorageResult<std::vector<std::int64_t>>::of(std::move(ids));
}

StorageResult<std::optional<OutboxCallData>> PostgresOutboxStore::lockDeliverable(const std::int64_t id) noexcept
{
  const StorageResult<std::vector<Row>> locked =
    query(std::string("SELECT o.id, o.client, o.endpoint, o.request, o.ordering_key, o.attempts, o.last_error FROM boxpp_outbox o "
                      "WHERE o.id = $1 AND o.status = 'Pending' AND ") +
            kFirstOfItsKey + " FOR UPDATE SKIP LOCKED",
          {std::to_string(id)});
  const std::vector<Row>* const rows = valueOf(locked);
  if (!rows)
  {
    return StorageResult<std::optional<OutboxCallData>>::fail(failureOf(locked));
  }

  const Row* const row = firstOf(*rows);
  if (!row)
  {
    return StorageResult<std::optional<OutboxCallData>>::of(std::nullopt);
  }

  const std::optional<std::string> rowId            = columnAt(*row, 0);
  const std::optional<std::string> attempts         = columnAt(*row, 5);
  const std::optional<std::int64_t> idNumber        = rowId ? detail::numberFromText<std::int64_t>(*rowId) : std::nullopt;
  const std::optional<std::uint32_t> attemptsNumber = attempts ? detail::numberFromText<std::uint32_t>(*attempts) : std::nullopt;
  const std::optional<std::string> client           = columnAt(*row, 1);
  const std::optional<std::string> endpoint         = columnAt(*row, 2);
  const std::optional<std::string> request          = columnAt(*row, 3);
  if (!idNumber || !attemptsNumber || !client || !endpoint || !request)
  {
    return StorageResult<std::optional<OutboxCallData>>::fail(StorageFault::Corrupt,
                                                              sql_.database() + ": boxpp_outbox row " + std::to_string(id) + " breaks its columns");
  }

  const CreateResult<OutboxCallData> call = OutboxCallDataValidator::create(OutboxCallData::Fields{
    .id           = *idNumber,
    .client       = *client,
    .endpoint     = *endpoint,
    .request      = *request,
    .ordering_key = columnAt(*row, 4),
    .attempts     = *attemptsNumber,
    .last_error   = columnAt(*row, 6),
  });
  if (!call.model)
  {
    return StorageResult<std::optional<OutboxCallData>>::fail(
      StorageFault::Corrupt, sql_.database() + ": boxpp_outbox row " + std::to_string(id) + ": " + call.error.value_or("refused"));
  }

  return StorageResult<std::optional<OutboxCallData>>::of(std::optional<OutboxCallData>(*call.model));
}

StorageResult<void> PostgresOutboxStore::markDelivered(const std::int64_t id) noexcept
{
  return execute("UPDATE boxpp_outbox SET status = $2, attempts = attempts + 1, last_error = NULL, delivered_at = now() WHERE id = $1",
                 {std::to_string(id), toStringStd(OutboxStatus::Delivered)});
}

StorageResult<void> PostgresOutboxStore::markRefused(const std::int64_t id, const std::string& reason) noexcept
{
  return execute("UPDATE boxpp_outbox SET status = $2, attempts = attempts + 1, last_error = $3 WHERE id = $1",
                 {std::to_string(id), toStringStd(OutboxStatus::Refused), reason});
}

StorageResult<void> PostgresOutboxStore::markRetry(const std::int64_t id, const std::string& error, const std::chrono::milliseconds after) noexcept
{
  return execute(
    "UPDATE boxpp_outbox SET attempts = attempts + 1, last_error = $2, next_attempt_at = now() + $3::bigint * interval '1 millisecond' WHERE id = $1",
    {std::to_string(id), error, std::to_string(after.count())});
}

StorageResult<void> PostgresOutboxStore::execute(const std::string& statement, const std::vector<std::optional<std::string>>& parameters) noexcept
{
  const StorageResult<std::vector<Row>> done = query(statement, parameters);
  return done.ok() ? StorageResult<void>::of() : StorageResult<void>::fail(failureOf(done));
}

StorageResult<std::vector<PostgresOutboxStore::Row>> PostgresOutboxStore::query(const std::string& statement,
                                                                                const std::vector<std::optional<std::string>>& parameters) noexcept
{
  PGconn* const connection = sql_.connection().native_handle();
  if (!connection)
  {
    return StorageResult<std::vector<Row>>::fail(StorageFault::Failed, sql_.database() + " connection: none");
  }

  std::vector<const char*> values;
  values.reserve(parameters.size());
  for (const std::optional<std::string>& parameter : parameters)
  {
    values.push_back(parameter ? parameter->c_str() : nullptr);
  }

  // libpq's C API: its counts are int.
  const std::unique_ptr<PGresult, void (*)(PGresult*)> result(
    PQexecParams(connection, statement.c_str(), static_cast<int>(values.size()), nullptr, values.data(), nullptr, nullptr, 0), &PQclear);
  const ExecStatusType status = result ? PQresultStatus(result.get()) : PGRES_FATAL_ERROR;
  if (status != PGRES_TUPLES_OK && status != PGRES_COMMAND_OK)
  {
    const std::string message = result ? PQresultErrorMessage(result.get()) : PQerrorMessage(connection);
    if (PQstatus(connection) != CONNECTION_OK)
    {
      return StorageResult<std::vector<Row>>::fail(StorageFault::Failed, sql_.database() + " connection: " + message);
    }

    const char* const state  = result ? PQresultErrorField(result.get(), PG_DIAG_SQLSTATE) : nullptr;
    const StorageFault fault = faultOfState(state ? std::string(state) : std::string());
    const bool busy          = fault == StorageFault::Retryable || fault == StorageFault::Failed;
    return StorageResult<std::vector<Row>>::fail(fault, sql_.database() + (busy ? " busy: " : ": ") + message);
  }

  std::vector<Row> rows;
  const std::int32_t rowCount    = PQntuples(result.get());
  const std::int32_t columnCount = PQnfields(result.get());
  for (std::int32_t row = 0; row < rowCount; ++row)
  {
    Row columns;
    for (std::int32_t column = 0; column < columnCount; ++column)
    {
      columns.push_back(PQgetisnull(result.get(), row, column) ? std::nullopt : std::optional<std::string>(PQgetvalue(result.get(), row, column)));
    }

    rows.push_back(std::move(columns));
  }

  return StorageResult<std::vector<Row>>::of(std::move(rows));
}

} // namespace boxpp
