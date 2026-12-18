#include "storage/detail/PostgresTx.hpp"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "AccountDataValidator.hpp"
#include "JournalEntryHeaderDataValidator.hpp"
#include "LockedAccountsDataValidator.hpp"
#include "PostedEntryDataValidator.hpp"
#include "WrittenJournalEntryDataValidator.hpp"
#include "db/ledger.h"
#include "generated/cpp/enums/AccountStatusConversions.hpp"
#include "generated/cpp/types/RequestHash.hpp"
#include "logic/core/AsResult.hpp"
#include "logic/core/ExpectValid.hpp"
#include "storage/LedgerDatabase.hpp"
#include "storage/RawSql.hpp"
#include "storage/detail/PostgresQueries.hpp"
#include "storage/detail/PostgresRows.hpp"

#include <charconv>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/Fnv1a.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/GuardedPostgres.hpp>
#include <boxpp/service/storage/postgres/PostgresColumns.hpp>
#include <boxpp/service/storage/postgres/PostgresRows.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

#include <libpq-fe.h>
#include <string_view>

// `auto` in this file names only a sqlpp11 type (a statement, a query's result, one of its rows), whose
// name is the library's own operation.

namespace ledger::pg
{

namespace
{

// A statement's parameters for libpq's PQexecParams, as text ($1, $2, …); NULL where a value is absent.
using Parameters = std::vector<std::optional<std::string>>;

// A new parameter holding `value`: its placeholder in the statement, cast to `type`.
std::string getParameter(Parameters& parameters, const std::optional<std::string>& value, const std::string& type) noexcept
{
  parameters.push_back(value);
  return "$" + std::to_string(parameters.size()) + "::" + type;
}

std::string getNumber(Parameters& parameters, const std::int64_t value) noexcept
{
  return getParameter(parameters, std::to_string(value), "bigint");
}

std::string getText(Parameters& parameters, const std::string& value) noexcept
{
  return getParameter(parameters, value, "text");
}

std::string getFlag(Parameters& parameters, const bool value) noexcept
{
  return getParameter(parameters, std::string(value ? "true" : "false"), "boolean");
}

// A libpq result, cleared when it goes.
using PgResult = std::unique_ptr<PGresult, void (*)(PGresult*)>;

// A prepared statement's name: its text's FNV-1a, so one text is one statement on a connection.
std::string getPreparedName(const std::string& sql) noexcept
{
  boxpp::Fnv1a hash;
  for (const std::uint8_t byte : sql)
  {
    hash.addByte(byte);
  }

  return "ledger_" + std::to_string(hash.value());
}

// What an owned transaction runs first, and how long a posting waits for an account another posting
// holds (LedgerSettings.db_lock_timeout; a lock timeout isn't retried). SET LOCAL lasts until the
// transaction ends.
std::vector<std::string> beginStatements(const ledger_api::DbLockTimeout& dbLockTimeout) noexcept
{
  const std::int64_t milliseconds = dbLockTimeout.value().count();
  return {"BEGIN", "SET LOCAL lock_timeout = '" + std::to_string(milliseconds) + "ms'"};
}

// Prepares `sql` on the connection under `name` unless it already is: once per connection (the
// first time it sees the text; a posting's statements take a few shapes), so PostgreSQL plans it
// once, not on every posting. The connections it prepared on are remembered by server process and
// socket, so a new connection prepares again. False when PostgreSQL refuses it.
bool prepareOnce(PGconn* const handle, const std::string& name, const std::string& sql, const std::uint64_t count) noexcept
{
  static std::mutex mutex;
  static std::set<std::string> prepared;
  const std::string key = std::to_string(PQbackendPID(handle)) + ":" + std::to_string(PQsocket(handle)) + ":" + name;
  {
    const std::lock_guard<std::mutex> lock(mutex);
    if (prepared.contains(key))
    {
      return true;
    }
  }

  const PgResult preparation(PQprepare(handle, name.c_str(), sql.c_str(), static_cast<int>(count), nullptr), PQclear);
  const char* const state    = preparation ? PQresultErrorField(preparation.get(), PG_DIAG_SQLSTATE) : nullptr;
  const bool alreadyPrepared = state && std::string_view(state) == "42P05";
  if (!preparation || (PQresultStatus(preparation.get()) != PGRES_COMMAND_OK && !alreadyPrepared))
  {
    return false;
  }

  const std::lock_guard<std::mutex> lock(mutex);
  prepared.insert(key);
  return true;
}

// The next result of a pipeline, and the null that ends it; null when the connection broke.
PgResult getNextPipelineResult(PGconn* const handle) noexcept
{
  PgResult result(PQgetResult(handle), PQclear);
  if (result)
  {
    const PgResult end(PQgetResult(handle), PQclear); // every query's results end with a null
  }

  return result;
}

// Runs `before`, the prepared `statements` (each its SQL and parameters), then `after`, in one round
// trip (libpq's pipeline mode): PostgreSQL runs them in order, and once one fails it skips the rest.
// The answers are the statements' results in order up to the first that failed, which may be one of
// `before`'s (then it is the only answer); none when nothing could be sent. `afterOk` says whether
// every statement of `after` ran.
std::vector<PgResult> executePipelinedStatements(PGconn* const handle,
                                                 const std::vector<std::string>& before,
                                                 const std::vector<std::pair<std::string, Parameters>>& statements,
                                                 const std::vector<std::string>& after,
                                                 bool& afterOk) noexcept
{
  afterOk = false;
  std::vector<std::string> names;
  std::vector<std::vector<const char*>> values;
  for (const auto& [sql, parameters] : statements)
  {
    // libpq counts parameters in an int: a posting has a few dozen values, far below its limit.
    const std::uint64_t count      = parameters.size();
    const std::string preparedName = getPreparedName(sql);
    if (count > 65535 || !prepareOnce(handle, preparedName, sql, count))
    {
      return {};
    }

    std::vector<const char*> statementValues;
    statementValues.reserve(parameters.size());
    for (const std::optional<std::string>& value : parameters)
    {
      statementValues.push_back(value ? value->c_str() : nullptr);
    }

    names.push_back(preparedName);
    values.push_back(std::move(statementValues));
  }

  if (PQenterPipelineMode(handle) != 1)
  {
    return {};
  }

  bool sent = true;
  for (const std::string& statement : before)
  {
    sent = sent && PQsendQueryParams(handle, statement.c_str(), 0, nullptr, nullptr, nullptr, nullptr, 0) == 1;
  }

  for (std::uint64_t index = 0; index < statements.size(); ++index)
  {
    const std::vector<const char*>& statementValues = values.at(index);

    sent =
      sent && PQsendQueryPrepared(handle, names.at(index).c_str(), static_cast<int>(statementValues.size()), statementValues.data(), nullptr, nullptr, 0) == 1;
  }

  for (const std::string& statement : after)
  {
    sent = sent && PQsendQueryParams(handle, statement.c_str(), 0, nullptr, nullptr, nullptr, nullptr, 0) == 1;
  }

  sent = sent && PQpipelineSync(handle) == 1;
  std::vector<PgResult> answers;
  bool failed = !sent;
  if (sent)
  {
    for (std::uint64_t index = 0; index < before.size(); ++index)
    {
      PgResult nextPipelineResult = getNextPipelineResult(handle);
      if (!failed && (!nextPipelineResult || PQresultStatus(nextPipelineResult.get()) != PGRES_COMMAND_OK))
      {
        failed = true;
        answers.push_back(std::move(nextPipelineResult));
      }
    }

    for (std::uint64_t index = 0; index < statements.size(); ++index)
    {
      PgResult nextPipelineResult = getNextPipelineResult(handle);
      if (!failed)
      {
        failed = !nextPipelineResult || PQresultStatus(nextPipelineResult.get()) != PGRES_TUPLES_OK;
        answers.push_back(std::move(nextPipelineResult));
      }
    }

    afterOk = !failed;
    for (std::uint64_t index = 0; index < after.size(); ++index)
    {
      const PgResult nextPipelineResult = getNextPipelineResult(handle);
      afterOk                           = afterOk && nextPipelineResult && PQresultStatus(nextPipelineResult.get()) == PGRES_COMMAND_OK;
    }

    const PgResult sync(PQgetResult(handle), PQclear); // PGRES_PIPELINE_SYNC, which no null follows
  }

  PQexitPipelineMode(handle);
  return answers;
}

// The same for one prepared statement: the first failure, else the statement's result; null when
// nothing could be sent.
PgResult executePipelined(PGconn* const handle,
                          const std::vector<std::string>& before,
                          const std::string& sql,
                          const Parameters& parameters,
                          const std::vector<std::string>& after,
                          bool& afterOk) noexcept
{
  std::vector<PgResult> answers = executePipelinedStatements(handle, before, {{sql, parameters}}, after, afterOk);
  return answers.empty() ? PgResult(nullptr, PQclear) : std::move(answers.at(0));
}

// The answer at `index` of a pipeline, or null when it never came (an earlier one failed).
const PGresult* answerAt(const std::vector<PgResult>& answers, const std::uint64_t index) noexcept
{
  return index < answers.size() ? answers.at(index).get() : nullptr;
}

template<typename Text>
std::optional<std::string> getTextOf(const std::optional<Text>& value) noexcept
{
  return value ? std::optional<std::string>(value->value()) : std::nullopt;
}

std::optional<std::string> getNumberOf(const std::optional<JournalEntryId>& value) noexcept
{
  return value ? std::optional<std::string>(std::to_string(boxpp::bigintOf(*value))) : std::nullopt;
}

// The journal entry's INSERT, inserting nothing on a duplicate key or reversal.
std::string getJournalEntryPart(const NewJournalEntryData& entry, Parameters& parameters) noexcept
{
  return "je AS (INSERT INTO ledger_journal_entry (operation_id, operation_version, reason_id, service, idempotency_key, request_hash, metadata, "
         "reverses_journal_entry_id, actor, comment) VALUES (" +
         getNumber(parameters, boxpp::enumColumn(entry.operation_id())) + ", " + getNumber(parameters, std::int64_t{entry.operation_version().value()}) + ", " +
         getNumber(parameters, boxpp::enumColumn(entry.reason_id())) + ", " + getText(parameters, entry.service().value()) + ", " +
         getParameter(parameters, getTextOf(entry.idempotency_key()), "text") + ", " + getText(parameters, entry.request_hash().value()) + ", " +
         getParameter(parameters, entry.metadata(), "jsonb") + ", " + getParameter(parameters, getNumberOf(entry.reverses_journal_entry_id()), "bigint") +
         ", " + getParameter(parameters, getTextOf(entry.actor()), "text") + ", " + getParameter(parameters, getTextOf(entry.comment()), "text") +
         ") ON CONFLICT DO NOTHING RETURNING id)";
}

std::string getLinksPart(const std::vector<JournalEntryLink>& links, Parameters& parameters) noexcept
{
  std::string rows;
  for (const JournalEntryLink& link : links)
  {
    rows += (rows.empty() ? "(" : ", (") + getNumber(parameters, boxpp::enumColumn(link.type_id())) + ", " + getText(parameters, link.ref().value()) + ")";
  }

  return "lk AS (INSERT INTO ledger_journal_entry_link (journal_entry_id, type_id, ref) SELECT je.id, v.type_id, v.ref FROM je, (VALUES " + rows +
         ") AS v (type_id, ref))";
}

// The transfers' ids from their sequence, numbered in order, then the transfers and their postings.
std::string getTransfersPart(const std::vector<TransferWriteData>& transfers, Parameters& parameters) noexcept
{
  std::string transferRows;
  std::string postingRows;
  std::int64_t order = 0;
  for (const TransferWriteData& transfer : transfers)
  {
    ++order;
    transferRows += (transferRows.empty() ? "(" : ", (") + getNumber(parameters, order) + ", " +
                    getNumber(parameters, boxpp::bigintOf(transfer.from_account_id())) + ", " +
                    getNumber(parameters, boxpp::bigintOf(transfer.to_account_id())) + ", " + getNumber(parameters, transfer.amount().value()) + ", " +
                    getParameter(parameters, getTextOf(transfer.group_ref()), "text") + ")";
    for (const PostingLegData* const leg : {&transfer.debit(), &transfer.credit()})
    {
      postingRows += (postingRows.empty() ? "(" : ", (") + getNumber(parameters, order) + ", " + getNumber(parameters, boxpp::bigintOf(leg->account_id())) +
                     ", " + getNumber(parameters, boxpp::bigintOf(leg->seq())) + ", " + getNumber(parameters, leg->amount().value()) + ", " +
                     getNumber(parameters, leg->balance_after().value()) + ")";
    }
  }

  return "tid AS (SELECT nextval('ledger_transfer_id_seq') AS id, ord FROM je, generate_series(1, " + std::to_string(order) +
         ") AS ord), "
         "tr AS (INSERT INTO ledger_transfer (id, journal_entry_id, from_account_id, to_account_id, amount, group_ref) "
         "SELECT tid.id, je.id, v.from_id, v.to_id, v.amount, v.group_ref FROM je, tid JOIN (VALUES " +
         transferRows +
         ") AS v (ord, from_id, to_id, amount, group_ref) USING (ord)), "
         "po AS (INSERT INTO ledger_posting (journal_entry_id, transfer_id, account_id, seq, amount, balance_after) "
         "SELECT je.id, tid.id, v.account_id, v.seq, v.amount, v.balance_after FROM je, tid JOIN (VALUES " +
         postingRows + ") AS v (ord, account_id, seq, amount, balance_after) USING (ord))";
}

// Every account's balance, seq and close in one UPDATE, each row guarded by the seq the engine locked.
std::string getAccountsPart(const std::vector<AccountWriteData>& accounts, Parameters& parameters) noexcept
{
  std::string rows;
  for (const AccountWriteData& account : accounts)
  {
    rows += (rows.empty() ? "(" : ", (") + getNumber(parameters, boxpp::bigintOf(account.account_id())) + ", " +
            getNumber(parameters, account.balance().value()) + ", " + getNumber(parameters, boxpp::bigintOf(account.seq())) + ", " +
            getNumber(parameters, boxpp::bigintOf(account.expected_seq())) + ", " + getFlag(parameters, account.close()) + ")";
  }

  const std::string open   = std::to_string(boxpp::enumColumn(AccountStatus::Open));
  const std::string closed = std::to_string(boxpp::enumColumn(AccountStatus::Closed));
  return "up AS (UPDATE ledger_account AS account SET balance = v.balance, seq = v.seq, "
         "status_id = CASE WHEN v.close AND account.status_id = " +
         open + " THEN " + closed +
         " ELSE account.status_id END, "
         "closed_at = CASE WHEN v.close AND account.status_id = " +
         open + " THEN now() ELSE account.closed_at END FROM je, (VALUES " + rows +
         ") AS v (id, balance, seq, expected_seq, close) WHERE account.id = v.id AND account.seq = v.expected_seq RETURNING account.id)";
}

std::optional<std::uint64_t> getNumberIn(const std::string_view text) noexcept
{
  std::uint64_t number    = 0;
  const char* const last  = text.data() + text.size(); // safe: from_chars reads [data, data + size)
  const auto [end, error] = std::from_chars(text.data(), last, number);
  return error == std::errc{} && end == last ? std::optional<std::uint64_t>(number) : std::nullopt;
}

boxpp::StorageError getFailureOfResult(const PGresult* const result, const PGconn* const connection) noexcept
{
  const char* const state   = result ? PQresultErrorField(result, PG_DIAG_SQLSTATE) : nullptr;
  const std::string code    = state ? state : "";
  const std::string message = result ? PQresultErrorMessage(result) : PQerrorMessage(connection);
  if (code == "40P01" || code == "40001")
  {
    return storageError(boxpp::StorageErrorType::Retryable, message);
  }

  if (code == "23505")
  {
    return storageError(boxpp::StorageErrorType::Duplicate, message);
  }

  return storageError(boxpp::StorageErrorType::Unavailable, message.empty() ? "the posting's write failed" : message);
}

// Reads the statement's one row: the journal entry's id (NULL on a duplicate), how many accounts the
// seq guards let through, and the transfers' ids in order.
boxpp::StorageResult<WrittenJournalEntryData> getWrittenFrom(const PGresult* const result, const std::uint64_t accounts) noexcept
{
  if (PQntuples(result) != 1 || PQnfields(result) != 3)
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(boxpp::StorageErrorType::Unavailable, "the posting's write answered no row");
  }

  if (PQgetisnull(result, 0, 0) == 1)
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(boxpp::StorageErrorType::Duplicate,
                                                                  "the idempotency key or the reversed journal entry is already recorded");
  }

  const std::optional<std::uint64_t> numberIn = getNumberIn(PQgetvalue(result, 0, 0));
  const std::optional<std::uint64_t> updated  = getNumberIn(PQgetvalue(result, 0, 1));
  if (!numberIn || !updated)
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(boxpp::StorageErrorType::Corrupt, "the posting's write answered an id that isn't a number");
  }

  if (*updated != accounts)
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(boxpp::StorageErrorType::ConcurrencyViolation,
                                                                  "seq guard failed on one of the posting's ledger accounts");
  }

  std::vector<TransferId> transferIds;
  const std::string ids = PQgetisnull(result, 0, 2) == 1 ? std::string() : std::string(PQgetvalue(result, 0, 2));
  for (std::uint64_t start = 0; start < ids.size();)
  {
    const std::uint64_t comma                  = ids.find(',', start) == std::string::npos ? ids.size() : ids.find(',', start);
    const std::optional<std::uint64_t> id      = getNumberIn(boxpp::slice(ids, start, comma - start));
    const std::optional<TransferId> transferId = id ? TransferId::create(*id).value : std::nullopt;
    if (!transferId)
    {
      return boxpp::StorageResult<WrittenJournalEntryData>::ofError(boxpp::StorageErrorType::Corrupt,
                                                                    "the posting's write answered a transfer id that isn't one");
    }

    transferIds.push_back(*transferId);
    start = comma + 1;
  }

  const std::optional<JournalEntryId> journalEntryId = JournalEntryId::create(*numberIn).value;
  if (!journalEntryId)
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(boxpp::StorageErrorType::Corrupt,
                                                                  "the posting's write answered a journal entry id that isn't one");
  }

  const Result<WrittenJournalEntryData> written = asResult(WrittenJournalEntryDataValidator::create({
    .journal_entry_id = *journalEntryId,
    .transfer_ids     = std::move(transferIds),
  }));

  return written.value ? boxpp::StorageResult<WrittenJournalEntryData>::of(*written.value)
                       : boxpp::StorageResult<WrittenJournalEntryData>::ofError(boxpp::StorageErrorType::Corrupt, written.error);
}

// The statement that finds a posting's accounts and locks them in ascending id order, creates the
// ones that don't exist yet (locked by their insert), and answers each one's id, balance, seq and
// status in the order asked.
std::string resolveAndLockStatement(const std::vector<Account>& accounts, Parameters& parameters) noexcept
{
  std::string rows;
  std::int64_t order = 0;
  for (const Account& account : accounts)
  {
    ++order;
    rows += (rows.empty() ? "(" : ", (") + getNumber(parameters, order) + ", " + getNumber(parameters, boxpp::enumColumn(account.type_id())) + ", " +
            getNumber(parameters, boxpp::bigintOf(account.owner_id())) + ", " + getNumber(parameters, boxpp::enumColumn(account.money_type_id())) + ", " +
            getNumber(parameters, boxpp::enumColumn(account.currency_id())) + ", " + getText(parameters, account.ref().value()) + ")";
  }

  const std::string sameAccount =
    "a.type_id = w.type_id AND a.owner_id = w.owner_id AND a.money_type_id = w.money_type_id AND "
    "a.currency_id = w.currency_id AND a.ref = w.ref";

  return "WITH wanted (ord, type_id, owner_id, money_type_id, currency_id, ref) AS (VALUES " + rows +
         "), "
         "found AS (SELECT w.ord, a.id, a.balance, a.seq, a.status_id FROM wanted w JOIN ledger_account a ON " +
         sameAccount +
         " ORDER BY a.id FOR UPDATE OF a), "
         "created AS (INSERT INTO ledger_account (type_id, owner_id, money_type_id, currency_id, ref, status_id) "
         "SELECT w.type_id, w.owner_id, w.money_type_id, w.currency_id, w.ref, " +
         std::to_string(boxpp::enumColumn(AccountStatus::Open)) +
         " FROM wanted w WHERE NOT EXISTS (SELECT 1 FROM found f WHERE f.ord = w.ord) "
         "ON CONFLICT DO NOTHING RETURNING id, type_id, owner_id, money_type_id, currency_id, ref, balance, seq, status_id) "
         "SELECT w.ord, coalesce(f.id, a.id), coalesce(f.balance, a.balance), coalesce(f.seq, a.seq), coalesce(f.status_id, a.status_id) "
         "FROM wanted w LEFT JOIN found f ON f.ord = w.ord LEFT JOIN created a ON " +
         sameAccount + " ORDER BY w.ord";
}

std::optional<std::int64_t> getSignedIn(const std::string_view text) noexcept
{
  std::int64_t number     = 0;
  const char* const last  = text.data() + text.size(); // safe: from_chars reads [data, data + size)
  const auto [end, error] = std::from_chars(text.data(), last, number);
  return error == std::errc{} && end == last ? std::optional<std::int64_t>(number) : std::nullopt;
}

// Row `row` of the statement above, for `account`: nullopt when the account was created by another
// posting after this statement's snapshot (its id is NULL here; the caller runs the statement again).
boxpp::StorageResult<std::optional<AccountData>> getAccountRow(const PGresult* const result, const std::int32_t row, const Account& account) noexcept
{
  if (PQgetisnull(result, row, 1) == 1)
  {
    return boxpp::StorageResult<std::optional<AccountData>>::of(std::nullopt);
  }

  const std::optional<std::int64_t> signedIn = getSignedIn(PQgetvalue(result, row, 1));
  const std::optional<std::int64_t> balance  = getSignedIn(PQgetvalue(result, row, 2));
  const std::optional<std::int64_t> seq      = getSignedIn(PQgetvalue(result, row, 3));
  const std::optional<std::int64_t> status   = getSignedIn(PQgetvalue(result, row, 4));

  const std::optional<AccountStatus> statusId =
    status && *status >= 0 && *status <= 255 ? ledger_api::fromInt<AccountStatus>(static_cast<std::uint8_t>(*status)) : std::nullopt;

  const std::optional<AccountId> accountId = signedIn && *signedIn > 0 ? AccountId::create(static_cast<std::uint64_t>(*signedIn)).value : std::nullopt;
  const std::optional<Cents> cents         = balance ? Cents::create(*balance).value : std::nullopt;
  const std::optional<Seq> version         = seq && *seq >= 0 ? Seq::create(static_cast<std::uint64_t>(*seq)).value : std::nullopt;
  if (!accountId || !cents || !version || !statusId)
  {
    return boxpp::StorageResult<std::optional<AccountData>>::ofError(boxpp::StorageErrorType::Corrupt,
                                                                     "ledger_account row of " + account.toJson() + " breaks its model");
  }

  const Result<AccountData> data = asResult(AccountDataValidator::create({
    .money_type_id = account.money_type_id(),
    .currency_id   = account.currency_id(),
    .type_id       = account.type_id(),
    .owner_id      = account.owner_id(),
    .ref           = account.ref(),
    .balance       = *cents,
    .status_id     = *statusId,
    .id            = *accountId,
    .seq           = *version,
  }));

  return data.value ? boxpp::StorageResult<std::optional<AccountData>>::of(*data.value)
                    : boxpp::StorageResult<std::optional<AccountData>>::ofError(boxpp::StorageErrorType::Corrupt, data.error);
}

// The rows of resolveAndLockStatement's answer, in the order of `accounts`; nullopt when one was
// created by another posting after the statement's snapshot (the caller runs it again).
boxpp::StorageResult<std::optional<std::vector<AccountData>>> getLockedRowsFrom(const PGresult* const result, const std::vector<Account>& accounts) noexcept
{
  if (static_cast<std::uint64_t>(PQntuples(result)) != accounts.size())
  {
    return boxpp::StorageResult<std::optional<std::vector<AccountData>>>::ofError(boxpp::StorageErrorType::Unavailable,
                                                                                  "resolving the posting's accounts answered the wrong number of rows");
  }

  std::vector<AccountData> rows;
  for (std::uint64_t index = 0; index < accounts.size(); ++index)
  {
    const boxpp::StorageResult<std::optional<AccountData>> accountRow = getAccountRow(result, static_cast<std::int32_t>(index), accounts.at(index));
    const std::optional<AccountData>* const read                      = valueOf(accountRow);
    if (!read)
    {
      return boxpp::StorageResult<std::optional<std::vector<AccountData>>>::ofError(errorOf(accountRow));
    }

    if (!*read)
    {
      return boxpp::StorageResult<std::optional<std::vector<AccountData>>>::of(std::nullopt);
    }

    rows.push_back(**read);
  }

  return boxpp::StorageResult<std::optional<std::vector<AccountData>>>::of(std::move(rows));
}

// The journal entry posted under a key, locked: its id and request hash ($1, the key).
std::string getPostedUnderKeyStatement(const IdempotencyKey& key, Parameters& parameters) noexcept
{
  return "SELECT id, request_hash FROM ledger_journal_entry WHERE idempotency_key = " + getText(parameters, key.value()) + " FOR UPDATE";
}

// getPostedUnderKeyStatement's answer: the entry, or nullopt when the key is new.
boxpp::StorageResult<std::optional<PostedEntryData>> getPostedEntryFrom(const PGresult* const result) noexcept
{
  if (PQntuples(result) == 0)
  {
    return boxpp::StorageResult<std::optional<PostedEntryData>>::of(std::nullopt);
  }

  const std::optional<std::int64_t> signedIn = getSignedIn(PQgetvalue(result, 0, 0));

  const std::optional<JournalEntryId> journalEntryId =
    signedIn && *signedIn > 0 ? JournalEntryId::create(static_cast<std::uint64_t>(*signedIn)).value : std::nullopt;

  const std::optional<ledger_api::RequestHash> hash = ledger_api::RequestHash::create(std::string(PQgetvalue(result, 0, 1))).value;
  if (!journalEntryId || !hash)
  {
    return boxpp::StorageResult<std::optional<PostedEntryData>>::ofError(boxpp::StorageErrorType::Corrupt, "ledger_journal_entry row breaks its model");
  }

  const Result<PostedEntryData> data = asResult(PostedEntryDataValidator::create({
    .id           = *journalEntryId,
    .request_hash = *hash,
  }));

  return data.value ? boxpp::StorageResult<std::optional<PostedEntryData>>::of(*data.value)
                    : boxpp::StorageResult<std::optional<PostedEntryData>>::ofError(boxpp::StorageErrorType::Corrupt, data.error);
}

} // namespace

PostgresTx::PostgresTx(boxpp::PostgresConnectionGuard guard, const ledger_api::DbLockTimeout& dbLockTimeout) noexcept
  : connection_(*guard)
  , guard_(std::move(guard))
  , beginStatements_(beginStatements(dbLockTimeout))
  , owned_(true)
{
}

PostgresTx::PostgresTx(sqlpp::postgresql::connection& connection) noexcept : connection_(connection), owned_(false), begun_(true)
{
}

PostgresTx::~PostgresTx() noexcept
{
  if (owned_ && begun_ && !done_)
  {
    execute(connection_, "ROLLBACK"); // nothing to do if it fails: the connection's transaction is lost either way
  }
}

boxpp::StorageResult<AccountId> PostgresTx::resolveAccount(const Account& account) noexcept
{
  if (const boxpp::StorageResult<void> failure = beginIfNeeded(); !failure.ok())
  {
    return boxpp::StorageResult<AccountId>::ofError(errorOf(failure));
  }

  return boxpp::guardedPostgres<AccountId>(ledgerDatabase,
                                           [&]
                                           {
                                             return accountIdCreatingIt(connection_, account);
                                           });
}

boxpp::StorageResult<std::vector<AccountData>> PostgresTx::resolveAndLockAccounts(const std::vector<Account>& accounts) noexcept
{
  if (accounts.empty())
  {
    return boxpp::StorageResult<std::vector<AccountData>>::of({});
  }

  PGconn* const handle = connection_.native_handle();
  // A second run sees an account another posting created after the first run's snapshot (its insert
  // waited for that posting and inserted nothing); a third would mean the database is misbehaving.
  for (std::uint32_t attempt = 0; attempt < 3; ++attempt)
  {
    Parameters parameters;
    const std::string sql = resolveAndLockStatement(accounts, parameters);
    bool unused           = false;
    const PgResult result = executePipelined(handle, begun_ ? std::vector<std::string>{} : beginStatements_, sql, parameters, {}, unused);
    begun_                = true; // sent: whatever it answered, the connection is in a transaction or the transaction is lost
    if (!result || PQresultStatus(result.get()) != PGRES_TUPLES_OK)
    {
      return boxpp::StorageResult<std::vector<AccountData>>::ofError(getFailureOfResult(result.get(), handle));
    }

    const boxpp::StorageResult<std::optional<std::vector<AccountData>>> lockedRowsFrom = getLockedRowsFrom(result.get(), accounts);
    const std::optional<std::vector<AccountData>>* const read                          = valueOf(lockedRowsFrom);
    if (!read)
    {
      return boxpp::StorageResult<std::vector<AccountData>>::ofError(errorOf(lockedRowsFrom));
    }

    if (*read)
    {
      return boxpp::StorageResult<std::vector<AccountData>>::of(**read);
    }
  }

  return boxpp::StorageResult<std::vector<AccountData>>::ofError(boxpp::StorageErrorType::Retryable, "a posting's new account was neither created nor found");
}

boxpp::StorageResult<LockedAccountsData> PostgresTx::lockAccountsAndFindPosted(const std::vector<Account>& accounts, const IdempotencyKey& key) noexcept
{
  if (accounts.empty())
  {
    return StorageTx::lockAccountsAndFindPosted(accounts, key);
  }

  PGconn* const handle = connection_.native_handle();
  // As resolveAndLockAccounts, with the key's journal entry read in the same round trip, after the
  // locks (PostgreSQL runs a pipeline's statements in order).
  for (std::uint32_t attempt = 0; attempt < 3; ++attempt)
  {
    Parameters lockParameters;
    const std::string lockSql = resolveAndLockStatement(accounts, lockParameters);
    Parameters keyParameters;
    const std::string postedUnderKeyStatement = getPostedUnderKeyStatement(key, keyParameters);
    bool unused                               = false;

    const std::vector<PgResult> answers = executePipelinedStatements(
      handle, begun_ ? std::vector<std::string>{} : beginStatements_, {{lockSql, lockParameters}, {postedUnderKeyStatement, keyParameters}}, {}, unused);

    begun_                       = true; // sent: whatever it answered, the connection is in a transaction or the transaction is lost
    const PGresult* const locked = answerAt(answers, 0);
    if (!locked || PQresultStatus(locked) != PGRES_TUPLES_OK)
    {
      return boxpp::StorageResult<LockedAccountsData>::ofError(getFailureOfResult(locked, handle));
    }

    const boxpp::StorageResult<std::optional<std::vector<AccountData>>> lockedRowsFrom = getLockedRowsFrom(locked, accounts);
    const std::optional<std::vector<AccountData>>* const read                          = valueOf(lockedRowsFrom);
    if (!read)
    {
      return boxpp::StorageResult<LockedAccountsData>::ofError(errorOf(lockedRowsFrom));
    }

    if (!*read)
    {
      continue;
    }

    const PGresult* const found = answerAt(answers, 1);
    if (!found || PQresultStatus(found) != PGRES_TUPLES_OK)
    {
      return boxpp::StorageResult<LockedAccountsData>::ofError(getFailureOfResult(found, handle));
    }

    const boxpp::StorageResult<std::optional<PostedEntryData>> postedEntryFrom = getPostedEntryFrom(found);
    const std::optional<PostedEntryData>* const postedBefore                   = valueOf(postedEntryFrom);
    if (!postedBefore)
    {
      return boxpp::StorageResult<LockedAccountsData>::ofError(errorOf(postedEntryFrom));
    }

    return boxpp::StorageResult<LockedAccountsData>::of(expectValid(LockedAccountsDataValidator::create({
                                                                      .accounts      = **read,
                                                                      .posted_before = *postedBefore,
                                                                    }),
                                                                    "locked accounts and the entry posted before"));
  }

  return boxpp::StorageResult<LockedAccountsData>::ofError(boxpp::StorageErrorType::Retryable, "a posting's new account was neither created nor found");
}

boxpp::StorageResult<std::vector<AccountData>> PostgresTx::lockAccounts(const std::vector<AccountId>& sortedIds) noexcept
{
  if (const boxpp::StorageResult<void> failure = beginIfNeeded(); !failure.ok())
  {
    return boxpp::StorageResult<std::vector<AccountData>>::ofError(errorOf(failure));
  }

  if (sortedIds.empty())
  {
    return boxpp::StorageResult<std::vector<AccountData>>::of({});
  }

  return boxpp::guardedPostgres<std::vector<AccountData>>(ledgerDatabase,
                                                          [&]
                                                          {
                                                            const db::ledger::LedgerAccount accounts{};
                                                            return boxpp::modelsFrom<AccountDataValidator>(
                                                              connection_(sqlpp::select(sqlpp::all_of(accounts))
                                                                            .from(accounts)
                                                                            .where(accounts.id.in(sqlpp::value_list(boxpp::bigintsOf(sortedIds))))
                                                                            .order_by(accounts.id.asc())
                                                                            .for_update()),
                                                              "ledger_account");
                                                          });
}

boxpp::StorageResult<std::optional<JournalEntryHeaderData>> PostgresTx::getByIdempotencyKey(const IdempotencyKey& key) noexcept
{
  if (const boxpp::StorageResult<void> failure = beginIfNeeded(); !failure.ok())
  {
    return boxpp::StorageResult<std::optional<JournalEntryHeaderData>>::ofError(errorOf(failure));
  }

  return boxpp::guardedPostgres<std::optional<JournalEntryHeaderData>>(
    ledgerDatabase,
    [&]
    {
      const db::ledger::LedgerJournalEntry journalEntries{};
      return boxpp::firstModel<JournalEntryHeaderDataValidator>(
        connection_(sqlpp::select(sqlpp::all_of(journalEntries)).from(journalEntries).where(journalEntries.idempotencyKey == key.value()).for_update()),
        "ledger_journal_entry");
    });
}

boxpp::StorageResult<std::optional<JournalEntryId>> PostgresTx::getReversal(const JournalEntryId& id) noexcept
{
  if (const boxpp::StorageResult<void> failure = beginIfNeeded(); !failure.ok())
  {
    return boxpp::StorageResult<std::optional<JournalEntryId>>::ofError(errorOf(failure));
  }

  return boxpp::guardedPostgres<std::optional<JournalEntryId>>(
    ledgerDatabase,
    [&]() -> boxpp::StorageResult<std::optional<JournalEntryId>>
    {
      const db::ledger::LedgerJournalEntry journalEntries{};

      auto found =
        connection_(sqlpp::select(journalEntries.id).from(journalEntries).where(journalEntries.reversesJournalEntryId == boxpp::bigintOf(id)).for_update());

      const auto* const row = boxpp::firstRow(found);
      if (!row)
      {
        return boxpp::StorageResult<std::optional<JournalEntryId>>::of(std::nullopt);
      }

      const boxpp::StorageResult<JournalEntryId> reversal = boxpp::idFrom<JournalEntryId>(row->id.value(), "ledger_journal_entry");
      return reversal.ok() ? boxpp::StorageResult<std::optional<JournalEntryId>>::of(*reversal.value)
                           : boxpp::StorageResult<std::optional<JournalEntryId>>::ofError(errorOf(reversal));
    });
}

boxpp::StorageResult<std::vector<JournalEntryId>> PostgresTx::getJournalEntriesWithLink(const JournalEntryLink& link) noexcept
{
  if (const boxpp::StorageResult<void> failure = beginIfNeeded(); !failure.ok())
  {
    return boxpp::StorageResult<std::vector<JournalEntryId>>::ofError(errorOf(failure));
  }

  return boxpp::guardedPostgres<std::vector<JournalEntryId>>(
    ledgerDatabase,
    [&]
    {
      const db::ledger::LedgerJournalEntryLink links{};
      return journalEntryIdsFrom(connection_(sqlpp::select(links.journalEntryId)
                                               .from(links)
                                               .where(links.typeId == boxpp::enumColumn(link.type_id()) && links.ref == link.ref().value())
                                               .order_by(links.journalEntryId.asc())
                                               .for_update()));
    });
}

// One posting in one statement, one round trip while its accounts are locked: the journal entry
// (ON CONFLICT DO NOTHING, so a duplicate inserts nothing and leaves the transaction usable), its
// links, its transfers (ids from their sequence, in order) and their postings, and every account's
// balance, seq and close, each guarded by the seq the engine locked. Values travel as parameters.
boxpp::StorageResult<WrittenJournalEntryData> PostgresTx::writeJournalEntry(const JournalEntryWriteData& write) noexcept
{
  Parameters parameters;
  std::string journalEntryPart = getJournalEntryPart(write.journal_entry(), parameters);
  if (!write.links().empty())
  {
    journalEntryPart += ", " + getLinksPart(write.links(), parameters);
  }

  if (!write.transfers().empty())
  {
    journalEntryPart += ", " + getTransfersPart(write.transfers(), parameters);
  }

  if (!write.accounts().empty())
  {
    journalEntryPart += ", " + getAccountsPart(write.accounts(), parameters);
  }

  const std::string updated     = write.accounts().empty() ? "0" : "(SELECT count(*) FROM up)";
  const std::string transferIds = write.transfers().empty() ? "NULL::text" : "(SELECT string_agg(id::text, ',' ORDER BY ord) FROM tid)";
  const std::string sql         = "WITH " + journalEntryPart + " SELECT (SELECT id FROM je), " + updated + ", " + transferIds;

  // The write is the posting's last statement, so an owned transaction commits with it: the accounts'
  // locks go a round trip sooner, and commit() then has nothing left to do.
  PGconn* const handle = connection_.native_handle();
  const bool commits   = owned_;
  bool committed       = false;

  const PgResult result = executePipelined(handle,
                                           begun_ ? std::vector<std::string>{} : beginStatements_,
                                           sql,
                                           parameters,
                                           commits ? std::vector<std::string>{"COMMIT"} : std::vector<std::string>{},
                                           committed);

  begun_ = true;
  if (!result || PQresultStatus(result.get()) != PGRES_TUPLES_OK)
  {
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(getFailureOfResult(result.get(), handle));
  }

  if (commits && !committed)
  {
    done_ = true; // a failed COMMIT ends the transaction
    return boxpp::StorageResult<WrittenJournalEntryData>::ofError(getFailureOfResult(nullptr, handle));
  }

  committed_ = commits;
  done_      = commits;
  return getWrittenFrom(result.get(), write.accounts().size());
}

boxpp::StorageResult<void> PostgresTx::closeAccount(const AccountId& id) noexcept
{
  if (const boxpp::StorageResult<void> failure = beginIfNeeded(); !failure.ok())
  {
    return failure;
  }

  return boxpp::guardedPostgres<void>(
    ledgerDatabase,
    [&]() -> boxpp::StorageResult<void>
    {
      const db::ledger::LedgerAccount accounts{};
      connection_(sqlpp::update(accounts)
                    .set(accounts.statusId = boxpp::enumColumn(AccountStatus::Closed), accounts.closedAt = std::chrono::system_clock::now())
                    .where(accounts.id == boxpp::bigintOf(id) && accounts.statusId == boxpp::enumColumn(AccountStatus::Open)));
      return boxpp::StorageResult<void>::of();
    });
}

boxpp::StorageResult<std::optional<JournalEntryData>> PostgresTx::getJournalEntry(const JournalEntryId& id) noexcept
{
  if (const boxpp::StorageResult<void> failure = beginIfNeeded(); !failure.ok())
  {
    return boxpp::StorageResult<std::optional<JournalEntryData>>::ofError(errorOf(failure));
  }

  return boxpp::guardedPostgres<std::optional<JournalEntryData>>(ledgerDatabase,
                                                                 [&]
                                                                 {
                                                                   return journalEntryWhereId(connection_, id);
                                                                 });
}

boxpp::StorageResult<std::optional<AccountData>> PostgresTx::getAccount(const AccountId& id) noexcept
{
  if (const boxpp::StorageResult<void> failure = beginIfNeeded(); !failure.ok())
  {
    return boxpp::StorageResult<std::optional<AccountData>>::ofError(errorOf(failure));
  }

  return boxpp::guardedPostgres<std::optional<AccountData>>(ledgerDatabase,
                                                            [&]
                                                            {
                                                              return accountWhereId(connection_, id);
                                                            });
}

boxpp::StorageResult<void> PostgresTx::commit() noexcept
{
  if (!owned_)
  {
    return boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable, "a joined transaction is committed by its owner");
  }

  if (committed_ || !begun_)
  {
    done_ = true;
    return boxpp::StorageResult<void>::of(); // committed with the write, or nothing ran
  }

  if (done_)
  {
    return boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable, "the transaction already ended");
  }

  done_ = true;
  return execute(connection_, "COMMIT");
}

boxpp::StorageResult<void> PostgresTx::rollback() noexcept
{
  if (!owned_)
  {
    return boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable, "a joined transaction is rolled back by its owner");
  }

  if (done_ || !begun_)
  {
    done_ = true;
    return boxpp::StorageResult<void>::of(); // the transaction already ended, or nothing ran
  }

  done_ = true;
  return execute(connection_, "ROLLBACK");
}

boxpp::StorageResult<void> PostgresTx::beginIfNeeded() noexcept
{
  if (begun_)
  {
    return boxpp::StorageResult<void>::of();
  }

  begun_ = true;
  return execute(connection_, beginStatements_.at(0) + "; " + beginStatements_.at(1));
}

} // namespace ledger::pg
