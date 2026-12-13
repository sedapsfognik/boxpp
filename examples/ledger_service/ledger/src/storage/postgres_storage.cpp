#include "ledger/storage/postgres_storage.h"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "AccountDataValidator.hpp"
#include "CheckpointDataValidator.hpp"
#include "JournalEntryDataValidator.hpp"
#include "JournalEntryHeaderDataValidator.hpp"
#include "JournalEntryLinkValidator.hpp"
#include "MoneyConfigSumDataValidator.hpp"
#include "PostingDataValidator.hpp"
#include "TransferDataValidator.hpp"
#include "db/ledger.h"

#include <chrono>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_reader.hpp>
#include <boxpp/safe.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

#include <string_view>
#include <type_traits>

namespace ledger::pg
{

namespace
{

// MoneyConfigSumData's `sum` field: the aggregate's column takes the field's name, so the row reads into it.
SQLPP_ALIAS_PROVIDER(sum)
SQLPP_ALIAS_PROVIDER(latest)

using Conn = sqlpp::postgresql::connection;

// --- Values → columns ---------------------------------------------------------------------------

// A u64 (a row id, a seq) as the BIGINT column holds it. A value past BIGINT's range can't be a
// stored one: it becomes BIGINT's largest, which no row reaches.
std::int64_t big(std::uint64_t v) noexcept
{
  constexpr std::uint64_t max = std::numeric_limits<std::int64_t>::max();
  return v > max ? std::numeric_limits<std::int64_t>::max() : static_cast<std::int64_t>(v);
}

// A strong u64 (AccountId, JournalEntryId, TransferId, OwnerId, Seq) as its BIGINT column.
template<class Strong>
std::int64_t big(const Strong& v) noexcept
{
  return big(std::uint64_t{v.value()});
}

// The exclusive lower bound of a scan: the given row id or seq, or below every one (-1) when absent.
template<class Strong>
std::int64_t after(const std::optional<Strong>& v) noexcept
{
  return v ? big(*v) : std::int64_t{-1};
}

// An enum as the integer column stores it (AccountStatus, AccountType, LinkType, …).
template<class E>
std::int64_t col(E e) noexcept
{
  return static_cast<std::int64_t>(ledger_api::toInt(e));
}

// Strong u64s as BIGINTs, for an IN list.
template<class Strong>
std::vector<std::int64_t> bigs(const std::vector<Strong>& values) noexcept
{
  std::vector<std::int64_t> out;
  out.reserve(values.size());
  for (const auto& v : values)
  {
    out.push_back(big(v));
  }
  return out;
}

// An optional text field as a nullable column: the model's strong string (an idempotency key, an
// actor) by its value, a plain string (the metadata JSON) as it is.
template<class T>
sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<T>& v)
{
  if (!v)
  {
    return sqlpp::value_or_null<sqlpp::text>(sqlpp::null);
  }
  if constexpr (std::is_same_v<T, std::string>)
  {
    return sqlpp::value_or_null(*v);
  }
  else
  {
    return sqlpp::value_or_null(std::string(v->value()));
  }
}

sqlpp::value_or_null_t<sqlpp::integer> idOrNull(const std::optional<JournalEntryId>& v)
{
  return v ? sqlpp::value_or_null(big(*v)) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null);
}

// --- The sqlpp11 boundary -----------------------------------------------------------------------

// A deadlock, a serialization failure or a lock timeout: the transaction is dead and has to be
// retried as a whole. sqlpp11 reports these SQLSTATEs (40P01, 40001, 55P03) as plain sql_errors.
bool retryable(const std::string& message) noexcept
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos ||
         message.find("lock timeout") != std::string::npos;
}

// The one place the ledger calls sqlpp11 (and the connection pool), which throw: fn() runs here,
// and what it throws becomes a StorageFailure. fn returns a StorageResult<T> or a StorageStatus.
// Everything that runs a query or reads a row (the helpers below that aren't noexcept, and the
// lambdas handed to guarded() and withConnection(), which may throw for that reason) is called only
// from inside an fn.
template<class Fn>
auto guarded(Fn&& fn) noexcept -> decltype(fn())
{
  using Out         = decltype(fn());
  const auto failed = [](StorageFault fault, const std::string& message) noexcept -> Out
  {
    if constexpr (std::is_same_v<Out, StorageStatus>)
    {
      return storageFailure(fault, message);
    }
    else
    {
      return Out::fail(fault, message);
    }
  };
  try // nothrow: sqlpp11
  {
    return fn();
  }
  catch (const sqlpp::postgresql::unique_violation& e)
  {
    return failed(StorageFault::Duplicate, e.what());
  }
  catch (const sqlpp::postgresql::broken_connection& e)
  {
    return failed(StorageFault::Failed, std::string("postgres connection: ") + e.what());
  }
  catch (const sqlpp::postgresql::sql_error& e)
  {
    return failed(retryable(e.what()) ? StorageFault::Retryable : StorageFault::Failed, e.what());
  }
  catch (const std::exception& e)
  {
    return failed(StorageFault::Failed, e.what());
  }
}

// The first row of a query's result, or nullptr when there is none (sqlpp11's front() on an empty
// result is undefined). Valid while `rows` lives and isn't advanced.
template<class Rows>
auto firstRow(Rows& rows) -> decltype(&*rows.begin())
{
  auto it = rows.begin();
  return it == rows.end() ? nullptr : &*it;
}

// --- Rows → models: boxpp's row reader ---------------------------------------------------------

StorageFailure corrupt(std::string_view table, const std::string& why) noexcept
{
  return storageFailure(StorageFault::Corrupt, std::string(table) + ": a stored row breaks its model: " + why);
}

// A row id (BIGINT) as its strong type; a negative one or one the type refuses is Corrupt.
template<class Id>
StorageResult<Id> idFrom(std::int64_t raw, std::string_view table) noexcept
{
  if (raw < 0)
  {
    return StorageResult<Id>::fail(corrupt(table, "a negative id"));
  }
  const auto id = made(Id::create(static_cast<std::uint64_t>(raw)));
  return id.value ? StorageResult<Id>::of(*id.value) : StorageResult<Id>::fail(corrupt(table, id.error));
}

// The model a validator builds (AccountDataValidator → AccountData).
template<class Created>
struct CreatedModel;

template<class M>
struct CreatedModel<boxpp::CreateResult<M>>
{
  using Type = M;
};

template<class Validator>
using ModelOf = typename CreatedModel<typename Validator::CreateResult>::Type;

// One result row read into its model by column name (boxpp's row reader): the columns have the
// model's field names, a column the model doesn't have (created_at, a posting's own id, a link's
// journal_entry_id) is ignored, NULL is an absent optional, integers are range-checked and enums
// come from their numbers. A row its model refuses is Corrupt.
template<class Validator, class Row>
StorageResult<ModelOf<Validator>> modelFrom(const Row& row, std::string_view table) noexcept
{
  using R = StorageResult<ModelOf<Validator>>;
  boxpp::PostgresSqlppRowReader reader(row); // not const: a validator reads through a mutable reader
  const auto model = made(Validator::create(reader));
  return model.value ? R::of(*model.value) : R::fail(corrupt(table, model.error));
}

// Every row of a result read into its model and handed to add(row, model), in order; the first row
// that breaks its model, or that add() refuses (a StorageStatus with a failure), fails the read.
template<class Validator, class Rows, class Add>
StorageStatus eachModel(Rows&& result, std::string_view table, Add&& add)
{
  for (const auto& row : result)
  {
    const auto model = modelFrom<Validator>(row, table);
    if (!model.ok())
    {
      return failureOf(model);
    }
    if (const auto refused = add(row, *model.value))
    {
      return refused;
    }
  }
  return std::nullopt;
}

// Every row of a result as its model.
template<class Validator, class Rows>
StorageResult<std::vector<ModelOf<Validator>>> modelsFrom(Rows&& result, std::string_view table)
{
  using R = StorageResult<std::vector<ModelOf<Validator>>>;
  std::vector<ModelOf<Validator>> out;
  const auto failed = eachModel<Validator>(std::forward<Rows>(result),
                                           table,
                                           [&out](const auto&, const ModelOf<Validator>& model) noexcept -> StorageStatus
                                           {
                                             out.push_back(model);
                                             return std::nullopt;
                                           });
  return failed ? R::fail(*failed) : R::of(std::move(out));
}

// The first row of a result as its model, if there is one.
template<class Validator, class Rows>
StorageResult<std::optional<ModelOf<Validator>>> firstModel(Rows&& result, std::string_view table)
{
  using R               = StorageResult<std::optional<ModelOf<Validator>>>;
  const auto* const row = firstRow(result);
  if (!row)
  {
    return R::of(std::nullopt);
  }
  const auto model = modelFrom<Validator>(*row, table);
  return model.ok() ? R::of(*model.value) : R::fail(failureOf(model));
}

// The journal entry ids a query of ledger_journal_entry_link selected (its journal_entry_id
// column), in order.
template<class Rows>
StorageResult<std::vector<JournalEntryId>> journalEntryIdsFrom(Rows&& result)
{
  using R = StorageResult<std::vector<JournalEntryId>>;
  std::vector<JournalEntryId> out;
  for (const auto& row : result)
  {
    const auto id = idFrom<JournalEntryId>(row.journalEntryId.value(), "ledger_journal_entry_link");
    if (!id.ok())
    {
      return R::fail(failureOf(id));
    }
    out.push_back(*id.value);
  }
  return R::of(std::move(out));
}

auto identifiedBy(const db::ledger::LedgerAccount& a, const Account& account)
{
  return a.typeId == col(account.type_id()) && a.ownerId == big(account.owner_id()) && a.moneyTypeId == col(account.money_type_id()) &&
         a.currencyId == col(account.currency_id()) && a.ref == account.ref().value();
}

StorageResult<std::optional<AccountData>> accountWhereId(Conn& c, const AccountId& id)
{
  const db::ledger::LedgerAccount a{};
  return firstModel<AccountDataValidator>(c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id == big(id))), "ledger_account");
}

// A journal entry as stored, before its links, transfers and postings are added.
JournalEntryData::Fields journalEntryFields(const JournalEntryHeaderData& header) noexcept
{
  return JournalEntryData::Fields{
    .template_id               = header.template_id(),
    .template_version          = header.template_version(),
    .reason_id                 = header.reason_id(),
    .service                   = header.service(),
    .idempotency_key           = header.idempotency_key(),
    .reverses_journal_entry_id = header.reverses_journal_entry_id(),
    .actor                     = header.actor(),
    .comment                   = header.comment(),
    .request_hash              = header.request_hash(),
    .metadata                  = header.metadata(),
    .id                        = header.id(),
    .links                     = {},
    .transfers                 = {},
    .postings                  = {},
  };
}

// The journal entries (headers in ascending id order) with what each posted: their links,
// transfers and postings, each read into its model, by journal entry id in [first, last].
StorageResult<std::vector<JournalEntryData>> withParts(Conn& c, const std::vector<JournalEntryHeaderData>& headers)
{
  using R                 = StorageResult<std::vector<JournalEntryData>>;
  const auto* const first = boxpp::firstOf(headers);
  const auto* const last  = boxpp::lastOf(headers);
  if (!first || !last)
  {
    return R::of({});
  }
  const std::int64_t lo = big(first->id());
  const std::int64_t hi = big(last->id());
  std::map<JournalEntryId, JournalEntryData::Fields> byId;
  for (const auto& header : headers)
  {
    byId.insert_or_assign(header.id(), journalEntryFields(header));
  }

  // JournalEntryLink has no journal_entry_id (a link belongs to the journal entry that holds it):
  // the column groups them.
  const db::ledger::LedgerJournalEntryLink l{};
  if (const auto failed = eachModel<JournalEntryLinkValidator>(c(sqlpp::select(sqlpp::all_of(l))
                                                                   .from(l)
                                                                   .where(l.journalEntryId >= lo && l.journalEntryId <= hi)
                                                                   .order_by(l.journalEntryId.asc(), l.typeId.asc(), l.ref.asc())),
                                                               "ledger_journal_entry_link",
                                                               [&byId](const auto& row, const JournalEntryLink& link) -> StorageStatus
                                                               {
                                                                 const auto owner =
                                                                   idFrom<JournalEntryId>(row.journalEntryId.value(), "ledger_journal_entry_link");
                                                                 if (!owner.ok())
                                                                 {
                                                                   return failureOf(owner);
                                                                 }
                                                                 if (auto* const fields = boxpp::valueAt(byId, *owner.value))
                                                                 {
                                                                   fields->links.push_back(link);
                                                                 }
                                                                 return std::nullopt;
                                                               }))
  {
    return R::fail(*failed);
  }
  const db::ledger::LedgerTransfer t{};
  if (const auto failed = eachModel<TransferDataValidator>(
        c(sqlpp::select(sqlpp::all_of(t)).from(t).where(t.journalEntryId >= lo && t.journalEntryId <= hi).order_by(t.id.asc())),
        "ledger_transfer",
        [&byId](const auto&, const TransferData& transfer) noexcept -> StorageStatus
        {
          if (auto* const fields = boxpp::valueAt(byId, transfer.journal_entry_id()))
          {
            fields->transfers.push_back(transfer);
          }
          return std::nullopt;
        }))
  {
    return R::fail(*failed);
  }
  const db::ledger::LedgerPosting p{};
  if (const auto failed =
        eachModel<PostingDataValidator>(c(sqlpp::select(sqlpp::all_of(p)).from(p).where(p.journalEntryId >= lo && p.journalEntryId <= hi).order_by(p.id.asc())),
                                        "ledger_posting",
                                        [&byId](const auto&, const PostingData& posting) noexcept -> StorageStatus
                                        {
                                          if (auto* const fields = boxpp::valueAt(byId, posting.journal_entry_id()))
                                          {
                                            fields->postings.push_back(posting);
                                          }
                                          return std::nullopt;
                                        }))
  {
    return R::fail(*failed);
  }

  std::vector<JournalEntryData> out;
  for (const auto& [id, fields] : byId)
  {
    const auto journalEntry = made(JournalEntryDataValidator::create(fields));
    if (!journalEntry.value)
    {
      return R::fail(corrupt("ledger_journal_entry", journalEntry.error));
    }
    out.push_back(*journalEntry.value);
  }
  return R::of(std::move(out));
}

StorageResult<std::optional<JournalEntryData>> journalEntryWhereId(Conn& c, const JournalEntryId& id)
{
  using R = StorageResult<std::optional<JournalEntryData>>;
  const db::ledger::LedgerJournalEntry je{};
  const auto header = firstModel<JournalEntryHeaderDataValidator>(c(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.id == big(id))), "ledger_journal_entry");
  if (!header.ok())
  {
    return R::fail(failureOf(header));
  }
  if (!header.value->has_value())
  {
    return R::of(std::nullopt);
  }
  const auto whole = withParts(c, {**header.value});
  if (!whole.ok())
  {
    return R::fail(failureOf(whole));
  }
  const auto* const journalEntry = boxpp::firstOf(*whole.value);
  return journalEntry ? R::of(*journalEntry) : R::of(std::nullopt);
}

class PgTx final : public StorageTx
{
public:
  // Owned: a borrowed connection (`conn`, held by `lease`) on which BEGIN already ran.
  PgTx(Lease lease, Conn& conn) noexcept : lease_(std::move(lease)), conn_(conn), owned_(true)
  {
  }

  // Joined: the caller's connection and transaction.
  explicit PgTx(Conn& conn) noexcept : conn_(conn), owned_(false)
  {
  }

  ~PgTx() override
  {
    if (owned_ && !done_)
    {
      execute(conn_, "ROLLBACK"); // nothing to do if it fails: the connection's transaction is lost either way
    }
  }

  StorageResult<AccountId> resolveAccount(const Account& account) noexcept override
  {
    using R = StorageResult<AccountId>;
    return guarded(
      [&]() -> R
      {
        const db::ledger::LedgerAccount a{};
        auto found = conn_(sqlpp::select(a.id).from(a).where(identifiedBy(a, account)));
        if (const auto* const row = firstRow(found))
        {
          return idFrom<AccountId>(row->id.value(), "ledger_account");
        }
        // A concurrent first posting may create the same account: whoever loses the race reads
        // the winner's row (ON CONFLICT waits for the winner's commit).
        auto created = conn_(sqlpp::postgresql::insert_into(a)
                               .set(a.typeId      = col(account.type_id()),
                                    a.ownerId     = big(account.owner_id()),
                                    a.moneyTypeId = col(account.money_type_id()),
                                    a.currencyId  = col(account.currency_id()),
                                    a.ref         = account.ref().value(),
                                    a.statusId    = col(AccountStatus::Open))
                               .on_conflict()
                               .do_nothing()
                               .returning(a.id));
        if (const auto* const row = firstRow(created))
        {
          return idFrom<AccountId>(row->id.value(), "ledger_account");
        }
        auto again            = conn_(sqlpp::select(a.id).from(a).where(identifiedBy(a, account)));
        const auto* const row = firstRow(again);
        if (!row)
        {
          return R::fail(StorageFault::Failed, "ledger account " + toText(account) + " neither created nor found");
        }
        return idFrom<AccountId>(row->id.value(), "ledger_account");
      });
  }

  StorageResult<std::vector<AccountData>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override
  {
    if (sortedIds.empty())
    {
      return StorageResult<std::vector<AccountData>>::of({});
    }
    return guarded(
      [&]
      {
        const db::ledger::LedgerAccount a{};
        return modelsFrom<AccountDataValidator>(
          conn_(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id.in(sqlpp::value_list(bigs(sortedIds)))).order_by(a.id.asc()).for_update()),
          "ledger_account");
      });
  }

  StorageResult<std::optional<JournalEntryHeaderData>> findByIdempotencyKey(const IdempotencyKey& key) noexcept override
  {
    return guarded(
      [&]
      {
        const db::ledger::LedgerJournalEntry je{};
        return firstModel<JournalEntryHeaderDataValidator>(
          conn_(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.idempotencyKey == key.value()).for_update()), "ledger_journal_entry");
      });
  }

  StorageResult<std::optional<JournalEntryId>> findReversalOf(const JournalEntryId& id) noexcept override
  {
    using R = StorageResult<std::optional<JournalEntryId>>;
    return guarded(
      [&]() -> R
      {
        const db::ledger::LedgerJournalEntry je{};
        auto found            = conn_(sqlpp::select(je.id).from(je).where(je.reversesJournalEntryId == big(id)).for_update());
        const auto* const row = firstRow(found);
        if (!row)
        {
          return R::of(std::nullopt);
        }
        const auto reversal = idFrom<JournalEntryId>(row->id.value(), "ledger_journal_entry");
        return reversal.ok() ? R::of(*reversal.value) : R::fail(failureOf(reversal));
      });
  }

  StorageResult<std::vector<JournalEntryId>> journalEntriesWithLink(const JournalEntryLink& link) noexcept override
  {
    return guarded(
      [&]
      {
        const db::ledger::LedgerJournalEntryLink l{};
        return journalEntryIdsFrom(conn_(sqlpp::select(l.journalEntryId)
                                           .from(l)
                                           .where(l.typeId == col(link.type_id()) && l.ref == link.ref().value())
                                           .order_by(l.journalEntryId.asc())
                                           .for_update()));
      });
  }

  StorageResult<JournalEntryId> insertJournalEntry(const NewJournalEntryData& journalEntry) noexcept override
  {
    using R = StorageResult<JournalEntryId>;
    // In PostgreSQL a failed statement aborts the whole transaction, but the engine still reads
    // after a duplicate key (to answer AlreadyPosted / IdempotencyConflict): the insert runs in a
    // savepoint, so only the insert is undone.
    if (const auto f = execute(conn_, "SAVEPOINT ledger_entry"))
    {
      return R::fail(*f);
    }
    const auto inserted = guarded(
      [&]() -> R
      {
        const db::ledger::LedgerJournalEntry je{};
        auto created          = conn_(sqlpp::postgresql::insert_into(je)
                               .set(je.templateId             = col(journalEntry.template_id()),
                                    je.templateVersion        = std::int64_t{journalEntry.template_version().value()},
                                    je.reasonId               = col(journalEntry.reason_id()),
                                    je.service                = journalEntry.service().value(),
                                    je.idempotencyKey         = textOrNull(journalEntry.idempotency_key()),
                                    je.requestHash            = journalEntry.request_hash().value(),
                                    je.metadata               = textOrNull(journalEntry.metadata()),
                                    je.reversesJournalEntryId = idOrNull(journalEntry.reverses_journal_entry_id()),
                                    je.actor                  = textOrNull(journalEntry.actor()),
                                    je.comment                = textOrNull(journalEntry.comment()))
                               .returning(je.id));
        const auto* const row = firstRow(created);
        return row ? idFrom<JournalEntryId>(row->id.value(), "ledger_journal_entry")
                   : R::fail(StorageFault::Failed, "the journal entry's INSERT returned no id");
      });
    if (inserted.ok())
    {
      const auto released = execute(conn_, "RELEASE SAVEPOINT ledger_entry");
      return released ? R::fail(*released) : inserted;
    }
    if (inserted.failure && inserted.failure->fault() == StorageFault::Duplicate)
    {
      if (const auto f = execute(conn_, "ROLLBACK TO SAVEPOINT ledger_entry"))
      {
        return R::fail(*f);
      }
    }
    return inserted;
  }

  StorageStatus insertLinks(const JournalEntryId& journalEntry, const std::vector<JournalEntryLink>& links) noexcept override
  {
    if (links.empty())
    {
      return std::nullopt;
    }
    return guarded(
      [&]() -> StorageStatus
      {
        const db::ledger::LedgerJournalEntryLink l{};
        auto insert = sqlpp::insert_into(l).columns(l.journalEntryId, l.typeId, l.ref);
        for (const auto& link : links)
        {
          insert.values.add(l.journalEntryId = big(journalEntry), l.typeId = col(link.type_id()), l.ref = link.ref().value());
        }
        conn_(insert);
        return std::nullopt;
      });
  }

  StorageResult<TransferId> insertTransfer(const NewTransferData& transfer) noexcept override
  {
    using R = StorageResult<TransferId>;
    return guarded(
      [&]() -> R
      {
        const db::ledger::LedgerTransfer t{};
        auto created          = conn_(sqlpp::postgresql::insert_into(t)
                               .set(t.journalEntryId = big(transfer.journal_entry_id()),
                                    t.fromAccountId  = big(transfer.from_account_id()),
                                    t.toAccountId    = big(transfer.to_account_id()),
                                    t.amount         = transfer.amount().value(),
                                    t.groupRef       = textOrNull(transfer.group_ref()))
                               .returning(t.id));
        const auto* const row = firstRow(created);
        return row ? idFrom<TransferId>(row->id.value(), "ledger_transfer") : R::fail(StorageFault::Failed, "the transfer's INSERT returned no id");
      });
  }

  StorageStatus insertPostings(const std::vector<PostingData>& postings) noexcept override
  {
    if (postings.empty())
    {
      return std::nullopt;
    }
    return guarded(
      [&]() -> StorageStatus
      {
        const db::ledger::LedgerPosting p{};
        auto insert = sqlpp::insert_into(p).columns(p.journalEntryId, p.transferId, p.accountId, p.seq, p.amount, p.balanceAfter);
        for (const auto& posting : postings)
        {
          insert.values.add(p.journalEntryId = big(posting.journal_entry_id()),
                            p.transferId     = big(posting.transfer_id()),
                            p.accountId      = big(posting.account_id()),
                            p.seq            = big(posting.seq()),
                            p.amount         = posting.amount().value(),
                            p.balanceAfter   = posting.balance_after().value());
        }
        conn_(insert);
        return std::nullopt;
      });
  }

  StorageResult<bool> updateAccount(const AccountData& updated, const Seq& expectedSeq) noexcept override
  {
    return guarded(
      [&]
      {
        const db::ledger::LedgerAccount a{};
        return StorageResult<bool>::of(conn_(sqlpp::update(a)
                                               .set(a.balance = updated.balance().value(), a.seq = big(updated.seq()))
                                               .where(a.id == big(updated.id()) && a.seq == big(expectedSeq))) == 1);
      });
  }

  StorageStatus closeAccount(const AccountId& id) noexcept override
  {
    return guarded(
      [&]() -> StorageStatus
      {
        const db::ledger::LedgerAccount a{};
        conn_(sqlpp::update(a)
                .set(a.statusId = col(AccountStatus::Closed), a.closedAt = std::chrono::system_clock::now())
                .where(a.id == big(id) && a.statusId == col(AccountStatus::Open)));
        return std::nullopt;
      });
  }

  StorageResult<std::optional<JournalEntryData>> loadJournalEntry(const JournalEntryId& id) noexcept override
  {
    return guarded(
      [&]
      {
        return journalEntryWhereId(conn_, id);
      });
  }

  StorageResult<std::optional<AccountData>> loadAccount(const AccountId& id) noexcept override
  {
    return guarded(
      [&]
      {
        return accountWhereId(conn_, id);
      });
  }

  StorageStatus commit() noexcept override
  {
    if (!owned_)
    {
      return storageFailure(StorageFault::Failed, "a joined transaction is committed by its owner");
    }
    done_ = true;
    return execute(conn_, "COMMIT");
  }

  StorageStatus rollback() noexcept override
  {
    if (!owned_)
    {
      return storageFailure(StorageFault::Failed, "a joined transaction is rolled back by its owner");
    }
    done_ = true;
    return execute(conn_, "ROLLBACK");
  }

private:
  Lease lease_;
  Conn& conn_;
  bool owned_;
  bool done_ = false;
};

} // namespace

StorageStatus execute(Conn& conn, const std::string& sql) noexcept
{
  return guarded(
    [&]() -> StorageStatus
    {
      conn.execute(sql);
      return std::nullopt;
    });
}

StorageStatus applyMigrationFile(Conn& conn, const std::string& path) noexcept
{
  const std::string all = [&path]() noexcept
  {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
  }();
  if (all.empty())
  {
    return storageFailure(StorageFault::Failed, "can't read migration " + path);
  }
  const std::uint64_t up   = all.find("-- migrate:up");
  const std::uint64_t down = all.find("-- migrate:down");
  const std::uint64_t from = up == std::string::npos ? 0 : up;
  return execute(conn, std::string(boxpp::slice(all, from, down == std::string::npos || down < from ? UINT64_MAX : down - from)));
}

PostgresStorage::PostgresStorage(ConnectionSource source) noexcept : source_(std::move(source))
{
}

namespace
{
// A connection from the source; a source that throws or lends nothing is a Failed result.
StorageResult<Lease> borrow(const ConnectionSource& source) noexcept
{
  return guarded(
    [&]
    {
      Lease lease = source ? source() : Lease{};
      return lease.conn ? StorageResult<Lease>::of(std::move(lease)) : StorageResult<Lease>::fail(StorageFault::Failed, "no postgres connection");
    });
}

// fn(conn) on a borrowed connection, guarded.
template<class Fn>
auto withConnection(const ConnectionSource& source, Fn&& fn) noexcept -> decltype(fn(std::declval<Conn&>()))
{
  using Out        = decltype(fn(std::declval<Conn&>()));
  const auto lease = borrow(source);
  Conn* const conn = lease.ok() ? lease.value->conn : nullptr;
  if (!conn)
  {
    if constexpr (std::is_same_v<Out, StorageStatus>)
    {
      return failureOf(lease);
    }
    else
    {
      return Out::fail(failureOf(lease));
    }
  }
  return guarded(
    [&]
    {
      return fn(*conn);
    });
}
} // namespace

StorageResult<std::unique_ptr<StorageTx>> PostgresStorage::begin() noexcept
{
  using R          = StorageResult<std::unique_ptr<StorageTx>>;
  auto lease       = borrow(source_);
  Conn* const conn = lease.ok() ? lease.value->conn : nullptr;
  if (!conn)
  {
    return R::fail(failureOf(lease));
  }
  if (const auto f = execute(*conn, "BEGIN"))
  {
    return R::fail(*f);
  }
  return R::of(std::make_unique<PgTx>(std::move(*lease.value), *conn));
}

std::unique_ptr<StorageTx> PostgresStorage::join(Conn& callerConnection) noexcept
{
  return std::make_unique<PgTx>(callerConnection);
}

StorageResult<std::optional<AccountData>> PostgresStorage::findAccount(const Account& account) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return firstModel<AccountDataValidator>(c(sqlpp::select(sqlpp::all_of(a)).from(a).where(identifiedBy(a, account))), "ledger_account");
                        });
}

StorageResult<std::optional<AccountData>> PostgresStorage::account(const AccountId& id) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          return accountWhereId(c, id);
                        });
}

StorageResult<std::vector<AccountData>> PostgresStorage::accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept
{
  if (types.empty())
  {
    return StorageResult<std::vector<AccountData>>::of({});
  }
  return withConnection(
    source_,
    [&](Conn& c)
    {
      const db::ledger::LedgerAccount a{};
      std::vector<std::int64_t> typeIds;
      for (const auto t : types)
      {
        typeIds.push_back(col(t));
      }
      return modelsFrom<AccountDataValidator>(
        c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.ownerId == big(owner) && a.typeId.in(sqlpp::value_list(typeIds))).order_by(a.id.asc())),
        "ledger_account");
    });
}

StorageResult<std::optional<JournalEntryData>> PostgresStorage::journalEntry(const JournalEntryId& id) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          return journalEntryWhereId(c, id);
                        });
}

StorageResult<std::vector<JournalEntryId>> PostgresStorage::journalEntriesByLink(const JournalEntryLink& link) noexcept
{
  return withConnection(
    source_,
    [&](Conn& c)
    {
      const db::ledger::LedgerJournalEntryLink l{};
      return journalEntryIdsFrom(
        c(sqlpp::select(l.journalEntryId).from(l).where(l.typeId == col(link.type_id()) && l.ref == link.ref().value()).order_by(l.journalEntryId.asc())));
    });
}

StorageResult<std::optional<JournalEntryId>> PostgresStorage::latestJournalEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept
{
  using R = StorageResult<std::optional<JournalEntryId>>;
  if (accounts.empty())
  {
    return R::of(std::nullopt);
  }
  return withConnection(source_,
                        [&](Conn& c) -> R
                        {
                          const db::ledger::LedgerPosting p{};
                          const db::ledger::LedgerJournalEntry je{};
                          auto found            = c(sqlpp::select(sqlpp::max(p.journalEntryId).as(latest))
                                           .from(p.join(je).on(je.id == p.journalEntryId))
                                           .where(p.accountId.in(sqlpp::value_list(bigs(accounts))) && je.templateId == col(templ)));
                          const auto* const row = firstRow(found);
                          if (!row || row->latest.is_null())
                          {
                            return R::of(std::nullopt);
                          }
                          const auto id = idFrom<JournalEntryId>(row->latest.value(), "ledger_posting");
                          return id.ok() ? R::of(*id.value) : R::fail(failureOf(id));
                        });
}

StorageResult<std::vector<TransferData>> PostgresStorage::transfersOf(const AccountId& account, std::uint64_t limit) noexcept
{
  return withConnection(
    source_,
    [&](Conn& c)
    {
      const db::ledger::LedgerTransfer t{};
      return modelsFrom<TransferDataValidator>(
        c(sqlpp::select(sqlpp::all_of(t)).from(t).where(t.fromAccountId == big(account) || t.toAccountId == big(account)).order_by(t.id.asc()).limit(limit)),
        "ledger_transfer");
    });
}

StorageResult<std::vector<AccountData>> PostgresStorage::accountsAfter(const std::optional<AccountId>& afterId, std::uint64_t limit) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return modelsFrom<AccountDataValidator>(
                            c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id > after(afterId)).order_by(a.id.asc()).limit(limit)), "ledger_account");
                        });
}

StorageResult<std::vector<PostingData>> PostgresStorage::postingsOf(const AccountId& account, const std::optional<Seq>& afterSeq) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerPosting p{};
                          return modelsFrom<PostingDataValidator>(
                            c(sqlpp::select(sqlpp::all_of(p)).from(p).where(p.accountId == big(account) && p.seq > after(afterSeq)).order_by(p.seq.asc())),
                            "ledger_posting");
                        });
}

StorageResult<std::vector<JournalEntryData>> PostgresStorage::journalEntriesAfter(const std::optional<JournalEntryId>& afterId, std::uint64_t limit) noexcept
{
  using R = StorageResult<std::vector<JournalEntryData>>;
  return withConnection(source_,
                        [&](Conn& c) -> R
                        {
                          const db::ledger::LedgerJournalEntry je{};
                          const auto headers = modelsFrom<JournalEntryHeaderDataValidator>(
                            c(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.id > after(afterId)).order_by(je.id.asc()).limit(limit)),
                            "ledger_journal_entry");
                          return headers.ok() ? withParts(c, *headers.value) : R::fail(failureOf(headers));
                        });
}

StorageResult<std::vector<MoneyConfigSumData>> PostgresStorage::balanceSumsByMoneyConfig() noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return modelsFrom<MoneyConfigSumDataValidator>(c(sqlpp::select(a.moneyTypeId, a.currencyId, sqlpp::sum(a.balance).as(sum))
                                                                             .from(a)
                                                                             .unconditionally()
                                                                             .group_by(a.moneyTypeId, a.currencyId)
                                                                             .order_by(a.moneyTypeId.asc(), a.currencyId.asc())),
                                                                         "ledger_account (sum by money config)");
                        });
}

StorageResult<std::vector<MoneyConfigSumData>> PostgresStorage::balanceSumsOfType(AccountType type) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return modelsFrom<MoneyConfigSumDataValidator>(c(sqlpp::select(a.moneyTypeId, a.currencyId, sqlpp::sum(a.balance).as(sum))
                                                                             .from(a)
                                                                             .where(a.typeId == col(type))
                                                                             .group_by(a.moneyTypeId, a.currencyId)
                                                                             .order_by(a.moneyTypeId.asc(), a.currencyId.asc())),
                                                                         "ledger_account (sum by money config)");
                        });
}

StorageResult<std::optional<CheckpointData>> PostgresStorage::checkpoint(const AccountId& account) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerReconciliationCheckpoint chk{};
                          return firstModel<CheckpointDataValidator>(c(sqlpp::select(sqlpp::all_of(chk)).from(chk).where(chk.accountId == big(account))),
                                                                     "ledger_reconciliation_checkpoint");
                        });
}

StorageStatus PostgresStorage::saveCheckpoint(const CheckpointData& checkpoint) noexcept
{
  const std::int64_t account = big(checkpoint.account_id());
  const std::int64_t seq     = big(checkpoint.verified_seq());
  const Amount balance       = checkpoint.verified_balance().value();
  return withConnection(source_,
                        [&](Conn& c) -> StorageStatus
                        {
                          const db::ledger::LedgerReconciliationCheckpoint chk{};
                          c(sqlpp::postgresql::insert_into(chk)
                              .set(chk.accountId = account, chk.verifiedSeq = seq, chk.verifiedBalance = balance)
                              .on_conflict(chk.accountId)
                              .do_update(chk.verifiedSeq = seq, chk.verifiedBalance = balance, chk.verifiedAt = std::chrono::system_clock::now()));
                          return std::nullopt;
                        });
}

StorageResult<std::vector<std::string>> PostgresStorage::verifyCatalog(const Catalog& catalog) noexcept
{
  using R = StorageResult<std::vector<std::string>>;
  return withConnection(
    source_,
    [&](Conn& c)
    {
      std::vector<std::string> diffs;
      const auto compare =
        [&diffs](const std::string& what, const std::map<std::int64_t, std::string>& expected, const std::map<std::int64_t, std::string>& actual) noexcept
      {
        for (const auto& [id, v] : expected)
        {
          const auto* const stored = boxpp::valueAt(actual, id);
          if (!stored)
          {
            diffs.push_back(what + " " + std::to_string(id) + " missing in DB");
          }
          else if (*stored != v)
          {
            diffs.push_back(what + " " + std::to_string(id) + ": DB has '" + *stored + "', code has '" + v + "'");
          }
        }
        for (const auto& [id, v] : actual)
        {
          if (!expected.contains(id))
          {
            diffs.push_back(what + " " + std::to_string(id) + " exists only in DB");
          }
        }
      };

      const auto ownerTypes = [&catalog]() noexcept
      {
        std::map<std::int64_t, std::string> m;
        for (const auto& [id, d] : catalog.ownerTypes())
        {
          m.insert_or_assign(col(id), d.code().value() + "|" + (d.has_owner_id() ? "1" : "0"));
        }
        return m;
      }();
      const db::ledger::LedgerOwnerType ok{};
      std::map<std::int64_t, std::string> dbOwnerTypes;
      for (const auto& r : c(sqlpp::select(ok.id, ok.code, ok.hasOwnerId).from(ok).unconditionally()))
      {
        dbOwnerTypes.insert_or_assign(r.id.value(), r.code.value() + "|" + (r.hasOwnerId.value() ? "1" : "0"));
      }
      compare("owner type", ownerTypes, dbOwnerTypes);

      const auto refTypes = [&catalog]() noexcept
      {
        std::map<std::int64_t, std::string> m;
        for (const auto& [id, d] : catalog.refTypes())
        {
          m.insert_or_assign(col(id), d.code().value());
        }
        return m;
      }();
      const db::ledger::LedgerRefType rk{};
      std::map<std::int64_t, std::string> dbRefTypes;
      for (const auto& r : c(sqlpp::select(rk.id, rk.code).from(rk).unconditionally()))
      {
        dbRefTypes.insert_or_assign(r.id.value(), r.code.value());
      }
      compare("ref type", refTypes, dbRefTypes);

      const auto linkTypes = [&catalog]() noexcept
      {
        std::map<std::int64_t, std::string> m;
        for (const auto& [id, d] : catalog.linkTypes())
        {
          m.insert_or_assign(col(id), d.code().value());
        }
        return m;
      }();
      const db::ledger::LedgerLinkType lk{};
      std::map<std::int64_t, std::string> dbLinkTypes;
      for (const auto& r : c(sqlpp::select(lk.id, lk.code).from(lk).unconditionally()))
      {
        dbLinkTypes.insert_or_assign(r.id.value(), r.code.value());
      }
      compare("link type", linkTypes, dbLinkTypes);

      const auto accountTypes = [&catalog]() noexcept
      {
        std::map<std::int64_t, std::string> m;
        for (const auto& [id, d] : catalog.accountTypes())
        {
          const auto& refType = d.ref_type_id();
          m.insert_or_assign(col(id),
                             d.code().value() + "|" + std::to_string(col(d.owner_type_id())) + "|" + (refType ? std::to_string(col(*refType)) : "NULL") + "|" +
                               (d.allow_negative() ? "1" : "0") + "|" + d.notes().value());
        }
        return m;
      }();
      const db::ledger::LedgerAccountType at{};
      std::map<std::int64_t, std::string> dbAccountTypes;
      for (const auto& r : c(sqlpp::select(at.id, at.code, at.ownerTypeId, at.refTypeId, at.allowNegative, at.notes).from(at).unconditionally()))
      {
        dbAccountTypes.insert_or_assign(r.id.value(),
                                        r.code.value() + "|" + std::to_string(r.ownerTypeId.value()) + "|" +
                                          (r.refTypeId.is_null() ? std::string("NULL") : std::to_string(r.refTypeId.value())) + "|" +
                                          (r.allowNegative.value() ? "1" : "0") + "|" + r.notes.value());
      }
      compare("account type", accountTypes, dbAccountTypes);
      return R::of(std::move(diffs));
    });
}

} // namespace ledger::pg
