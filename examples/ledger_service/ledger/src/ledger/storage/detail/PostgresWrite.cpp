#include "ledger/storage/detail/PostgresWrite.hpp"

#include "WrittenJournalEntryDataValidator.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/StorageFailures.hpp"
#include "ledger/storage/detail/PostgresColumns.hpp"
#include "ledger/storage/detail/SqlParameters.hpp"

#include <charconv>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

#include <libpq-fe.h>
#include <string_view>

namespace ledger::pg
{

namespace
{

template<typename Text>
std::optional<std::string> textOf(const std::optional<Text>& value) noexcept
{
  return value ? std::optional<std::string>(value->value()) : std::nullopt;
}

std::optional<std::string> numberOf(const std::optional<JournalEntryId>& value) noexcept
{
  return value ? std::optional<std::string>(std::to_string(asBigint(*value))) : std::nullopt;
}

// The journal entry's INSERT, inserting nothing on a duplicate key or reversal.
std::string journalEntryPart(const NewJournalEntryData& entry, SqlParameters& parameters) noexcept
{
  return "je AS (INSERT INTO ledger_journal_entry (operation_id, operation_version, reason_id, service, idempotency_key, request_hash, metadata, "
         "reverses_journal_entry_id, actor, comment) VALUES (" +
         parameters.number(enumAsBigint(entry.operation_id())) + ", " + parameters.number(std::int64_t{entry.operation_version().value()}) + ", " +
         parameters.number(enumAsBigint(entry.reason_id())) + ", " + parameters.text(entry.service().value()) + ", " +
         parameters.add(textOf(entry.idempotency_key()), "text") + ", " + parameters.text(entry.request_hash().value()) + ", " +
         parameters.add(entry.metadata(), "jsonb") + ", " + parameters.add(numberOf(entry.reverses_journal_entry_id()), "bigint") + ", " +
         parameters.add(textOf(entry.actor()), "text") + ", " + parameters.add(textOf(entry.comment()), "text") + ") ON CONFLICT DO NOTHING RETURNING id)";
}

std::string linksPart(const std::vector<JournalEntryLink>& links, SqlParameters& parameters) noexcept
{
  std::string rows;
  for (const JournalEntryLink& link : links)
  {
    rows += (rows.empty() ? "(" : ", (") + parameters.number(enumAsBigint(link.type_id())) + ", " + parameters.text(link.ref().value()) + ")";
  }
  return "lk AS (INSERT INTO ledger_journal_entry_link (journal_entry_id, type_id, ref) SELECT je.id, v.type_id, v.ref FROM je, (VALUES " + rows +
         ") AS v (type_id, ref))";
}

// The transfers' ids from their sequence, numbered in order, then the transfers and their postings.
std::string transfersPart(const std::vector<TransferWriteData>& transfers, SqlParameters& parameters) noexcept
{
  std::string transferRows;
  std::string postingRows;
  std::int64_t order = 0;
  for (const TransferWriteData& transfer : transfers)
  {
    ++order;
    transferRows += (transferRows.empty() ? "(" : ", (") + parameters.number(order) + ", " + parameters.number(asBigint(transfer.from_account_id())) + ", " +
                    parameters.number(asBigint(transfer.to_account_id())) + ", " + parameters.number(transfer.amount().value()) + ", " +
                    parameters.add(textOf(transfer.group_ref()), "text") + ")";
    for (const PostingLegData* const leg : {&transfer.debit(), &transfer.credit()})
    {
      postingRows += (postingRows.empty() ? "(" : ", (") + parameters.number(order) + ", " + parameters.number(asBigint(leg->account_id())) + ", " +
                     parameters.number(asBigint(leg->seq())) + ", " + parameters.number(leg->amount().value()) + ", " +
                     parameters.number(leg->balance_after().value()) + ")";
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
std::string accountsPart(const std::vector<AccountWriteData>& accounts, SqlParameters& parameters) noexcept
{
  std::string rows;
  for (const AccountWriteData& account : accounts)
  {
    rows += (rows.empty() ? "(" : ", (") + parameters.number(asBigint(account.account_id())) + ", " + parameters.number(account.balance().value()) + ", " +
            parameters.number(asBigint(account.seq())) + ", " + parameters.number(asBigint(account.expected_seq())) + ", " + parameters.flag(account.close()) +
            ")";
  }
  const std::string open   = std::to_string(enumAsBigint(AccountStatus::Open));
  const std::string closed = std::to_string(enumAsBigint(AccountStatus::Closed));
  return "up AS (UPDATE ledger_account AS account SET balance = v.balance, seq = v.seq, "
         "status_id = CASE WHEN v.close AND account.status_id = " +
         open + " THEN " + closed +
         " ELSE account.status_id END, "
         "closed_at = CASE WHEN v.close AND account.status_id = " +
         open + " THEN now() ELSE account.closed_at END FROM je, (VALUES " + rows +
         ") AS v (id, balance, seq, expected_seq, close) WHERE account.id = v.id AND account.seq = v.expected_seq RETURNING account.id)";
}

std::optional<std::uint64_t> numberIn(const std::string_view text) noexcept
{
  std::uint64_t number    = 0;
  const char* const last  = text.data() + text.size(); // safe: from_chars reads [data, data + size)
  const auto [end, error] = std::from_chars(text.data(), last, number);
  return error == std::errc{} && end == last ? std::optional<std::uint64_t>(number) : std::nullopt;
}

StorageFailure failureOfResult(const PGresult* const result, const PGconn* const connection) noexcept
{
  const char* const state   = result ? PQresultErrorField(result, PG_DIAG_SQLSTATE) : nullptr;
  const std::string code    = state ? state : "";
  const std::string message = result ? PQresultErrorMessage(result) : PQerrorMessage(connection);
  if (code == "40P01" || code == "40001")
  {
    return storageFailure(StorageFault::Retryable, message);
  }
  if (code == "23505")
  {
    return storageFailure(StorageFault::Duplicate, message);
  }
  return storageFailure(StorageFault::Failed, message.empty() ? "the posting's write failed" : message);
}

// Reads the statement's one row: the journal entry's id (NULL on a duplicate), how many accounts the
// seq guards let through, and the transfers' ids in order.
StorageResult<WrittenJournalEntryData> writtenFrom(const PGresult* const result, const std::uint64_t accounts) noexcept
{
  if (PQntuples(result) != 1 || PQnfields(result) != 3)
  {
    return StorageResult<WrittenJournalEntryData>::fail(StorageFault::Failed, "the posting's write answered no row");
  }
  if (PQgetisnull(result, 0, 0) == 1)
  {
    return StorageResult<WrittenJournalEntryData>::fail(StorageFault::Duplicate, "the idempotency key or the reversed journal entry is already recorded");
  }
  const std::optional<std::uint64_t> journalEntry = numberIn(PQgetvalue(result, 0, 0));
  const std::optional<std::uint64_t> updated      = numberIn(PQgetvalue(result, 0, 1));
  if (!journalEntry || !updated)
  {
    return StorageResult<WrittenJournalEntryData>::fail(StorageFault::Corrupt, "the posting's write answered an id that isn't a number");
  }
  if (*updated != accounts)
  {
    return StorageResult<WrittenJournalEntryData>::fail(StorageFault::ConcurrencyViolation, "seq guard failed on one of the posting's ledger accounts");
  }
  std::vector<TransferId> transferIds;
  const std::string ids = PQgetisnull(result, 0, 2) == 1 ? std::string() : std::string(PQgetvalue(result, 0, 2));
  for (std::uint64_t start = 0; start < ids.size();)
  {
    const std::uint64_t comma                  = ids.find(',', start) == std::string::npos ? ids.size() : ids.find(',', start);
    const std::optional<std::uint64_t> id      = numberIn(boxpp::slice(ids, start, comma - start));
    const std::optional<TransferId> transferId = id ? TransferId::create(*id).value : std::nullopt;
    if (!transferId)
    {
      return StorageResult<WrittenJournalEntryData>::fail(StorageFault::Corrupt, "the posting's write answered a transfer id that isn't one");
    }
    transferIds.push_back(*transferId);
    start = comma + 1;
  }
  const std::optional<JournalEntryId> journalEntryId = JournalEntryId::create(*journalEntry).value;
  if (!journalEntryId)
  {
    return StorageResult<WrittenJournalEntryData>::fail(StorageFault::Corrupt, "the posting's write answered a journal entry id that isn't one");
  }
  const Result<WrittenJournalEntryData> written = asResult(WrittenJournalEntryDataValidator::create({
    .journal_entry_id = *journalEntryId,
    .transfer_ids     = std::move(transferIds),
  }));
  return written.value ? StorageResult<WrittenJournalEntryData>::of(*written.value)
                       : StorageResult<WrittenJournalEntryData>::fail(StorageFault::Corrupt, written.error);
}

} // namespace

StorageResult<WrittenJournalEntryData> writeJournalEntry(sqlpp::postgresql::connection& connection, const JournalEntryWriteData& write) noexcept
{
  SqlParameters parameters;
  std::string parts = journalEntryPart(write.journal_entry(), parameters);
  if (!write.links().empty())
  {
    parts += ", " + linksPart(write.links(), parameters);
  }
  if (!write.transfers().empty())
  {
    parts += ", " + transfersPart(write.transfers(), parameters);
  }
  if (!write.accounts().empty())
  {
    parts += ", " + accountsPart(write.accounts(), parameters);
  }
  const std::string updated     = write.accounts().empty() ? "0" : "(SELECT count(*) FROM up)";
  const std::string transferIds = write.transfers().empty() ? "NULL::text" : "(SELECT string_agg(id::text, ',' ORDER BY ord) FROM tid)";
  const std::string sql         = "WITH " + parts + " SELECT (SELECT id FROM je), " + updated + ", " + transferIds;

  PGconn* const handle                  = connection.native_handle();
  const std::vector<const char*> values = parameters.pointers();
  const std::unique_ptr<PGresult, void (*)(PGresult*)> result(
    PQexecParams(handle, sql.c_str(), parameters.count(), nullptr, values.data(), nullptr, nullptr, 0), PQclear);
  if (!result || PQresultStatus(result.get()) != PGRES_TUPLES_OK)
  {
    return StorageResult<WrittenJournalEntryData>::fail(failureOfResult(result.get(), handle));
  }
  return writtenFrom(result.get(), write.accounts().size());
}

} // namespace ledger::pg
