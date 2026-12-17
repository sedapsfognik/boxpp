#include "enums/OutboxStatusConversions.hpp"
#include "generated/cpp/boxpp/OutboxCallDataValidator.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/outbox/PostgresOutboxStore.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/PostgresErrors.hpp>
#include <sqlpp11/postgresql/connection.h>

#include <libpq-fe.h>

namespace boxpp
{

namespace
{

std::optional<std::string> columnAt(const std::vector<std::optional<std::string>>& row, const std::uint64_t index) noexcept
{
  const std::optional<std::string>* const column = elementAt(row, index);
  return column ? *column : std::nullopt;
}

// The ids as a PostgreSQL array literal, a bigint[] parameter: {1,2,3}.
std::string idArray(const std::vector<std::int64_t>& ids) noexcept
{
  std::string text = "{";
  for (const std::int64_t id : ids)
  {
    text += (text.size() > 1 ? "," : "") + std::to_string(id);
  }

  return text + "}";
}

// The values as a PostgreSQL array literal, a text[] parameter: each element quoted with its backslashes and
// quotes escaped, std::nullopt as NULL.
std::string textArray(const std::vector<std::optional<std::string>>& values) noexcept
{
  std::string text;
  for (const std::optional<std::string>& value : values)
  {
    text += text.empty() ? "{" : ",";
    if (!value)
    {
      text += "NULL";
      continue;
    }

    text += '"';
    for (const char character : *value)
    {
      if (character == '"' || character == '\\')
      {
        text += '\\';
      }

      text += character;
    }

    text += '"';
  }

  return (text.empty() ? "{" : text) + "}";
}

// A call from its row: id, client, endpoint, request, ordering_key, attempts, last_error.
StorageResult<OutboxCallData> callFrom(const std::vector<std::optional<std::string>>& row, const std::string& database) noexcept
{
  const std::optional<std::string> rowId            = columnAt(row, 0);
  const std::optional<std::string> attempts         = columnAt(row, 5);
  const std::optional<std::int64_t> idNumber        = rowId ? detail::numberFromText<std::int64_t>(*rowId) : std::nullopt;
  const std::optional<std::uint32_t> attemptsNumber = attempts ? detail::numberFromText<std::uint32_t>(*attempts) : std::nullopt;
  const std::optional<std::string> client           = columnAt(row, 1);
  const std::optional<std::string> endpoint         = columnAt(row, 2);
  const std::optional<std::string> request          = columnAt(row, 3);
  if (!idNumber || !attemptsNumber || !client || !endpoint || !request)
  {
    return StorageResult<OutboxCallData>::ofError(StorageErrorType::Corrupt, database + ": a boxpp_outbox row breaks its columns");
  }

  const CreateResult<OutboxCallData> call = OutboxCallDataValidator::create(OutboxCallData::Fields{
    .id           = *idNumber,
    .client       = *client,
    .endpoint     = *endpoint,
    .request      = *request,
    .ordering_key = columnAt(row, 4),
    .attempts     = *attemptsNumber,
    .last_error   = columnAt(row, 6),
  });
  if (!call.model)
  {
    return StorageResult<OutboxCallData>::ofError(StorageErrorType::Corrupt,
                                                  database + ": boxpp_outbox row " + std::to_string(*idNumber) + ": " + call.error.value_or("refused"));
  }

  return StorageResult<OutboxCallData>::of(*call.model);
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

StorageResult<std::vector<OutboxStore::Written>> PostgresOutboxStore::add(const std::vector<NewOutboxCallData>& calls,
                                                                          const std::chrono::milliseconds lease) noexcept
{
  if (calls.empty())
  {
    return StorageResult<std::vector<Written>>::of({});
  }

  std::vector<std::optional<std::string>> clients;
  std::vector<std::optional<std::string>> endpoints;
  std::vector<std::optional<std::string>> requests;
  std::vector<std::optional<std::string>> keys;
  for (const NewOutboxCallData& call : calls)
  {
    clients.push_back(call.client());
    endpoints.push_back(call.endpoint());
    requests.push_back(call.request());
    keys.push_back(call.ordering_key());
  }

  // One statement for the transaction's calls, in their order (ids follow it): each held back when a pending call
  // of its key is stored (the partial index boxpp_outbox_ordering; the statement doesn't see its own rows, so a
  // transaction's calls never hold each other back), due now if held, else after the lease.
  const StorageResult<std::vector<Row>> inserted = query(
    "INSERT INTO boxpp_outbox (client, endpoint, request, ordering_key, next_attempt_at) "
    "SELECT c.client, c.endpoint, c.request, c.ordering_key, CASE WHEN c.ordering_key IS NOT NULL AND EXISTS "
    "(SELECT 1 FROM boxpp_outbox e WHERE e.ordering_key = c.ordering_key AND e.status = 'Pending') THEN now() "
    "ELSE now() + $5::bigint * interval '1 millisecond' END "
    "FROM unnest($1::text[], $2::text[], $3::text[], $4::text[]) WITH ORDINALITY AS c(client, endpoint, request, ordering_key, position) "
    "ORDER BY c.position RETURNING id, client, endpoint, request, ordering_key, attempts, last_error, next_attempt_at <= now()",
    {textArray(clients), textArray(endpoints), textArray(requests), textArray(keys), std::to_string(lease.count())});
  const std::vector<Row>* const rows = valueOf(inserted);
  if (!rows)
  {
    return StorageResult<std::vector<Written>>::ofError(errorOf(inserted));
  }

  if (rows->size() != calls.size())
  {
    return StorageResult<std::vector<Written>>::ofError(StorageErrorType::Corrupt,
                                                        sql_.database() + ": boxpp_outbox insert returned " + std::to_string(rows->size()) + " rows for " +
                                                          std::to_string(calls.size()) + " calls");
  }

  std::vector<Written> written;
  for (const Row& row : *rows)
  {
    const StorageResult<OutboxCallData> read = callFrom(row, sql_.database());
    const OutboxCallData* const call         = valueOf(read);
    if (!call)
    {
      return StorageResult<std::vector<Written>>::ofError(errorOf(read));
    }

    written.push_back(Written{
      .call = *call,
      .held = columnAt(row, 7) == std::optional<std::string>("t"),
    });
  }

  // RETURNING's order isn't the insert's: by id, which is.
  std::sort(written.begin(),
            written.end(),
            [](const Written& left, const Written& right)
            {
              return left.call.id() < right.call.id();
            });
  return StorageResult<std::vector<Written>>::of(std::move(written));
}

StorageResult<std::vector<OutboxCallData>> PostgresOutboxStore::claimDue(const std::uint32_t limit, const std::chrono::milliseconds lease) noexcept
{
  // The queue claim, one statement: the due heads of their keys, oldest first, rows another worker holds
  // skipped, pushed `lease` ahead.
  const StorageResult<std::vector<Row>> claimed = query(
    "UPDATE boxpp_outbox o SET next_attempt_at = now() + $2::bigint * interval '1 millisecond' "
    "FROM (SELECT d.id FROM boxpp_outbox d WHERE d.status = 'Pending' AND d.next_attempt_at <= now() "
    "AND (d.ordering_key IS NULL OR NOT EXISTS (SELECT 1 FROM boxpp_outbox e WHERE e.ordering_key = d.ordering_key "
    "AND e.status = 'Pending' AND e.id < d.id)) ORDER BY d.id LIMIT $1::bigint FOR UPDATE OF d SKIP LOCKED) c WHERE o.id = c.id "
    "RETURNING o.id, o.client, o.endpoint, o.request, o.ordering_key, o.attempts, o.last_error",
    {std::to_string(limit), std::to_string(lease.count())});
  const std::vector<Row>* const rows = valueOf(claimed);
  if (!rows)
  {
    return StorageResult<std::vector<OutboxCallData>>::ofError(errorOf(claimed));
  }

  std::vector<OutboxCallData> calls;
  for (const Row& row : *rows)
  {
    const StorageResult<OutboxCallData> read = callFrom(row, sql_.database());
    const OutboxCallData* const call         = valueOf(read);
    if (!call)
    {
      return StorageResult<std::vector<OutboxCallData>>::ofError(errorOf(read));
    }

    calls.push_back(*call);
  }

  std::sort(calls.begin(),
            calls.end(),
            [](const OutboxCallData& left, const OutboxCallData& right)
            {
              return left.id() < right.id();
            });
  return StorageResult<std::vector<OutboxCallData>>::of(std::move(calls));
}

StorageResult<void> PostgresOutboxStore::removeDelivered(const std::vector<std::int64_t>& ids) noexcept
{
  if (ids.empty())
  {
    return StorageResult<void>::of();
  }

  return execute("DELETE FROM boxpp_outbox WHERE id = ANY($1::bigint[])", {idArray(ids)});
}

StorageResult<void> PostgresOutboxStore::markDue(const std::vector<std::int64_t>& ids) noexcept
{
  if (ids.empty())
  {
    return StorageResult<void>::of();
  }

  return execute("UPDATE boxpp_outbox SET next_attempt_at = now() WHERE id = ANY($1::bigint[])", {idArray(ids)});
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
  return done.ok() ? StorageResult<void>::of() : StorageResult<void>::ofError(errorOf(done));
}

StorageResult<std::vector<PostgresOutboxStore::Row>> PostgresOutboxStore::query(const std::string& statement,
                                                                                const std::vector<std::optional<std::string>>& parameters) noexcept
{
  PGconn* const connection = sql_.connection().native_handle();
  if (!connection)
  {
    return StorageResult<std::vector<Row>>::ofError(StorageErrorType::Unavailable, sql_.database() + " connection: none");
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
      return StorageResult<std::vector<Row>>::ofError(StorageErrorType::Unavailable, sql_.database() + " connection: " + message);
    }

    const char* const state     = result ? PQresultErrorField(result.get(), PG_DIAG_SQLSTATE) : nullptr;
    const StorageErrorType type = postgresErrorType(state ? std::string_view(state) : std::string_view());
    const bool busy             = type == StorageErrorType::Retryable || type == StorageErrorType::Unavailable;
    return StorageResult<std::vector<Row>>::ofError(type, sql_.database() + (busy ? " busy: " : ": ") + message);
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
