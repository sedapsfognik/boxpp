#include "ledger/storage/postgres_storage.h"

#include "ledger/storage/rows.h"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "AccountRowValidator.hpp"
#include "CheckpointRowValidator.hpp"
#include "EntryLinkValidator.hpp"
#include "JournalEntryRowValidator.hpp"
#include "PostingRowValidator.hpp"
#include "TransferRowValidator.hpp"
#include "UnitSumValidator.hpp"
#include "db/ledger.h"

#include <chrono>
#include <fstream>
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

// UnitSum's `sum` field: the aggregate's column takes the field's name, so the row reads into it.
SQLPP_ALIAS_PROVIDER(sum)
SQLPP_ALIAS_PROVIDER(latest)

using Conn = sqlpp::postgresql::connection;

// Row ids are unsigned in the engine and BIGINT in PostgreSQL.
std::int64_t s(std::uint64_t v) noexcept
{
  return static_cast<std::int64_t>(v);
}

std::uint64_t u(std::int64_t v) noexcept
{
  return static_cast<std::uint64_t>(v);
}

// An enum as the integer column stores it (AccountStatus, AccountType, LinkType, …).
template<class E>
std::int64_t col(E e) noexcept
{
  return static_cast<std::int64_t>(ledger_api::toInt(e));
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

sqlpp::value_or_null_t<sqlpp::integer> idOrNull(const std::optional<ledger_api::EntryId>& v)
{
  return v ? sqlpp::value_or_null(s(v->value())) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null);
}

// A deadlock, a serialization failure or a lock timeout: the transaction is dead and has to be
// retried as a whole. sqlpp11 reports these SQLSTATEs (40P01, 40001, 55P03) as plain sql_errors.
bool retryable(const std::string& message) noexcept
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos ||
         message.find("lock timeout") != std::string::npos;
}

// The one place the ledger calls sqlpp11 (and the connection pool), which throw: fn() runs here,
// and what it throws becomes a StorageFailure. fn returns a StorageResult<T> or a StorageStatus.
// Everything that runs a query or reads a row (the helpers below that aren't noexcept) is called
// only from inside an fn.
template<class Fn>
auto guarded(Fn&& fn) noexcept -> decltype(fn())
{
  using Out         = decltype(fn());
  const auto failed = [](StorageFault fault, std::string message) -> Out
  {
    if constexpr (std::is_same_v<Out, StorageStatus>)
    {
      return storageFailure(fault, std::move(message));
    }
    else
    {
      return Out::fail(fault, std::move(message));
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

// The model a validator builds (AccountRowValidator → AccountRow).
template<class Created>
struct CreatedModel;

template<class M>
struct CreatedModel<boxpp::CreateResult<M>>
{
  using Type = M;
};

template<class Validator>
using ModelOf = typename CreatedModel<typename Validator::CreateResult>::Type;

template<class Validator>
using ModelPtr = std::shared_ptr<const ModelOf<Validator>>;

// One result row read into its model by column name (boxpp's row reader): the columns have the
// model's field names, a column the model doesn't have (created_at, a posting's own id, a link's
// entry_id) is ignored, NULL is an absent optional, integers are range-checked and enums come from
// their numbers. A row its model refuses is Corrupt.
template<class Validator, class Row>
StorageResult<ModelPtr<Validator>> modelFrom(const Row& row, std::string_view table) noexcept
{
  using R = StorageResult<ModelPtr<Validator>>;
  boxpp::PostgresSqlppRowReader reader(row); // not const: a validator reads through a mutable reader
  const auto [model, error] = Validator::create(reader);
  if (!model)
  {
    return R::fail(StorageFault::Corrupt, std::string(table) + ": a stored row breaks its model: " + error.value_or("invalid"));
  }
  return R::of(model);
}

// Every row of a result read into its model and handed to add(row, model), in order (model is never
// null); the first row that breaks its model fails the read.
template<class Validator, class Rows, class Add>
StorageStatus eachModel(Rows&& result, std::string_view table, Add&& add)
{
  for (const auto& row : result)
  {
    const auto model = modelFrom<Validator>(row, table);
    if (!model.ok())
    {
      return model.failure;
    }
    if (model.value)
    {
      add(row, model.value);
    }
  }
  return std::nullopt;
}

// Every row of a result as its model.
template<class Validator, class Rows>
StorageResult<std::vector<ModelPtr<Validator>>> modelsFrom(Rows&& result, std::string_view table)
{
  using R = StorageResult<std::vector<ModelPtr<Validator>>>;
  std::vector<ModelPtr<Validator>> out;
  const auto failed = eachModel<Validator>(std::forward<Rows>(result),
                                           table,
                                           [&](const auto&, const ModelPtr<Validator>& model)
                                           {
                                             out.push_back(model);
                                           });
  return failed ? R::fail(*failed) : R::of(std::move(out));
}

// The first row of a result as its model, or nullptr when there is none.
template<class Validator, class Rows>
StorageResult<ModelPtr<Validator>> firstModel(Rows&& result, std::string_view table)
{
  const auto* const row = firstRow(result);
  return row ? modelFrom<Validator>(*row, table) : StorageResult<ModelPtr<Validator>>::of(nullptr);
}

auto keyIs(const db::ledger::LedgerAccount& a, const AccountKey& k)
{
  return a.accountType == col(k.type) and a.ownerId == s(k.owner) and a.moneyType == col(k.unit.moneyType) and a.currency == col(k.unit.currency) and
         a.ref == k.ref;
}

StorageResult<AccountRow::CPtr> accountWhereId(Conn& c, AccountId id)
{
  const db::ledger::LedgerAccount a{};
  return firstModel<AccountRowValidator>(c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id == s(id))), "ledger_account");
}

// What a journal entry posted, each read into its model, apart from the entry's own row.
struct EntryDetails
{
  std::vector<EntryLink> links;
  std::vector<TransferRow> transfers;
  std::vector<PostingRow> postings;
};

using DetailsById = std::map<JournalEntryId, EntryDetails>;

// The links, transfers and postings of the entries with ids in [lo, hi], by entry id.
StorageResult<DetailsById> loadDetails(Conn& c, JournalEntryId lo, JournalEntryId hi)
{
  using R = StorageResult<DetailsById>;
  DetailsById byId;
  const db::ledger::LedgerJournalEntryLink l{};
  // EntryLink has no entry_id (a link belongs to the entry that holds it): the column groups them.
  if (const auto failed = eachModel<EntryLinkValidator>(
        c(sqlpp::select(sqlpp::all_of(l)).from(l).where(l.entryId >= s(lo) and l.entryId <= s(hi)).order_by(l.entryId.asc(), l.linkType.asc(), l.ref.asc())),
        "ledger_journal_entry_link",
        [&](const auto& row, const EntryLink::CPtr& link)
        {
          if (link)
          {
            byId.try_emplace(u(row.entryId.value())).first->second.links.push_back(*link);
          }
        }))
  {
    return R::fail(*failed);
  }
  const db::ledger::LedgerTransfer t{};
  if (const auto failed =
        eachModel<TransferRowValidator>(c(sqlpp::select(sqlpp::all_of(t)).from(t).where(t.entryId >= s(lo) and t.entryId <= s(hi)).order_by(t.id.asc())),
                                        "ledger_transfer",
                                        [&](const auto&, const TransferRow::CPtr& transfer)
                                        {
                                          if (transfer)
                                          {
                                            byId.try_emplace(transfer->entry_id().value()).first->second.transfers.push_back(*transfer);
                                          }
                                        }))
  {
    return R::fail(*failed);
  }
  const db::ledger::LedgerPosting p{};
  if (const auto failed =
        eachModel<PostingRowValidator>(c(sqlpp::select(sqlpp::all_of(p)).from(p).where(p.entryId >= s(lo) and p.entryId <= s(hi)).order_by(p.id.asc())),
                                       "ledger_posting",
                                       [&](const auto&, const PostingRow::CPtr& posting)
                                       {
                                         if (posting)
                                         {
                                           byId.try_emplace(posting->entry_id().value()).first->second.postings.push_back(*posting);
                                         }
                                       }))
  {
    return R::fail(*failed);
  }
  return R::of(std::move(byId));
}

// An entry's row with what it posted.
StorageResult<StoredEntry::CPtr> storedWith(const JournalEntryRow& header, const DetailsById& details) noexcept
{
  const EntryDetails none{};
  const auto it         = details.find(header.id().value());
  const EntryDetails& d = it == details.end() ? none : it->second;
  return stored(rows::storedEntry(header, d.links, d.transfers, d.postings));
}

StorageResult<StoredEntry::CPtr> loadEntryWith(Conn& c, JournalEntryId id)
{
  using R = StorageResult<StoredEntry::CPtr>;
  const db::ledger::LedgerJournalEntry je{};
  const auto header = firstModel<JournalEntryRowValidator>(c(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.id == s(id))), "ledger_journal_entry");
  if (!header.ok())
  {
    return R::fail(*header.failure);
  }
  if (!header.value)
  {
    return R::of(nullptr);
  }
  const auto details = loadDetails(c, id, id);
  return details.ok() ? storedWith(*header.value, details.value) : R::fail(*details.failure);
}

class PgTx final : public StorageTx
{
public:
  // Owned: a borrowed connection on which BEGIN already ran.
  explicit PgTx(Lease lease) noexcept : lease_(std::move(lease)), conn_(lease_.conn), owned_(true)
  {
  }

  // Joined: the caller's connection and transaction.
  explicit PgTx(Conn& conn) noexcept : conn_(&conn), owned_(false)
  {
  }

  ~PgTx() override
  {
    if (owned_ && !done_)
    {
      execute(*conn_, "ROLLBACK"); // nothing to do if it fails: the connection's transaction is lost either way
    }
  }

  StorageResult<AccountId> resolveAccount(const AccountKey& k) noexcept override
  {
    return guarded(
      [&]() -> StorageResult<AccountId>
      {
        const db::ledger::LedgerAccount a{};
        auto found = (*conn_)(sqlpp::select(a.id).from(a).where(keyIs(a, k)));
        if (const auto* const row = firstRow(found))
        {
          return StorageResult<AccountId>::of(u(row->id.value()));
        }
        // A concurrent first posting may create the same account: whoever loses the race reads
        // the winner's row (ON CONFLICT waits for the winner's commit).
        auto created = (*conn_)(sqlpp::postgresql::insert_into(a)
                                  .set(a.accountType = col(k.type),
                                       a.ownerId     = s(k.owner),
                                       a.moneyType   = col(k.unit.moneyType),
                                       a.currency    = col(k.unit.currency),
                                       a.ref         = k.ref,
                                       a.status      = col(ledger_api::AccountStatus::Open))
                                  .on_conflict()
                                  .do_nothing()
                                  .returning(a.id));
        if (const auto* const row = firstRow(created))
        {
          return StorageResult<AccountId>::of(u(row->id.value()));
        }
        auto again            = (*conn_)(sqlpp::select(a.id).from(a).where(keyIs(a, k)));
        const auto* const row = firstRow(again);
        if (!row)
        {
          return StorageResult<AccountId>::fail(StorageFault::Failed, "ledger account " + k.toString() + " neither created nor found");
        }
        return StorageResult<AccountId>::of(u(row->id.value()));
      });
  }

  StorageResult<std::vector<AccountRow::CPtr>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override
  {
    using R = StorageResult<std::vector<AccountRow::CPtr>>;
    if (sortedIds.empty())
    {
      return R::of({});
    }
    return guarded(
      [&]
      {
        const db::ledger::LedgerAccount a{};
        std::vector<std::int64_t> ids;
        for (const auto id : sortedIds)
        {
          ids.push_back(s(id));
        }
        return modelsFrom<AccountRowValidator>(
          (*conn_)(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id.in(sqlpp::value_list(ids))).order_by(a.id.asc()).for_update()), "ledger_account");
      });
  }

  StorageResult<JournalEntryRow::CPtr> findByIdempotencyKey(const std::string& key) noexcept override
  {
    return guarded(
      [&]
      {
        const db::ledger::LedgerJournalEntry je{};
        return firstModel<JournalEntryRowValidator>((*conn_)(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.idempotencyKey == key).for_update()),
                                                    "ledger_journal_entry");
      });
  }

  StorageResult<std::optional<JournalEntryId>> findReversalOf(JournalEntryId id) noexcept override
  {
    using R = StorageResult<std::optional<JournalEntryId>>;
    return guarded(
      [&]
      {
        const db::ledger::LedgerJournalEntry je{};
        auto found            = (*conn_)(sqlpp::select(je.id).from(je).where(je.reversesEntryId == s(id)).for_update());
        const auto* const row = firstRow(found);
        return !row ? R::of(std::nullopt) : R::of(u(row->id.value()));
      });
  }

  StorageResult<std::vector<JournalEntryId>> entriesWithLink(const Link& link) noexcept override
  {
    using R = StorageResult<std::vector<JournalEntryId>>;
    return guarded(
      [&]
      {
        const db::ledger::LedgerJournalEntryLink l{};
        std::vector<JournalEntryId> out;
        for (const auto& r :
             (*conn_)(sqlpp::select(l.entryId).from(l).where(l.linkType == col(link.type) and l.ref == link.ref).order_by(l.entryId.asc()).for_update()))
        {
          out.push_back(u(r.entryId.value()));
        }
        return R::of(std::move(out));
      });
  }

  StorageResult<JournalEntryId> insertEntry(const NewEntry& entry) noexcept override
  {
    using R = StorageResult<JournalEntryId>;
    // In PostgreSQL a failed statement aborts the whole transaction, but the engine still reads
    // after a duplicate key (to answer AlreadyPosted / IdempotencyConflict): the insert runs in a
    // savepoint, so only the insert is undone.
    if (const auto f = execute(*conn_, "SAVEPOINT ledger_entry"))
    {
      return R::fail(*f);
    }
    const auto inserted = guarded(
      [&]
      {
        const db::ledger::LedgerJournalEntry je{};
        auto created          = (*conn_)(sqlpp::postgresql::insert_into(je)
                                  .set(je.journalTemplate = col(entry.journal_template()),
                                       je.templateVersion = static_cast<std::int64_t>(entry.template_version().value()),
                                       je.reason          = col(entry.reason()),
                                       je.service         = entry.service().value(),
                                       je.idempotencyKey  = textOrNull(entry.idempotency_key()),
                                       je.requestHash     = entry.request_hash().value(),
                                       je.metadata        = textOrNull(entry.metadata()),
                                       je.reversesEntryId = idOrNull(entry.reverses_entry_id()),
                                       je.actor           = textOrNull(entry.actor()),
                                       je.comment         = textOrNull(entry.comment()))
                                  .returning(je.id));
        const auto* const row = firstRow(created);
        return row ? R::of(u(row->id.value())) : R::fail(StorageFault::Failed, "the journal entry's INSERT returned no id");
      });
    if (inserted.ok())
    {
      const auto released = execute(*conn_, "RELEASE SAVEPOINT ledger_entry");
      return released ? R::fail(*released) : inserted;
    }
    if (inserted.failure->fault == StorageFault::Duplicate)
    {
      if (const auto f = execute(*conn_, "ROLLBACK TO SAVEPOINT ledger_entry"))
      {
        return R::fail(*f);
      }
    }
    return inserted;
  }

  StorageStatus insertLinks(JournalEntryId entry, const std::vector<Link>& links) noexcept override
  {
    if (links.empty())
    {
      return std::nullopt;
    }
    return guarded(
      [&]() -> StorageStatus
      {
        const db::ledger::LedgerJournalEntryLink l{};
        auto insert = sqlpp::insert_into(l).columns(l.entryId, l.linkType, l.ref);
        for (const auto& link : links)
        {
          insert.values.add(l.entryId = s(entry), l.linkType = col(link.type), l.ref = link.ref);
        }
        (*conn_)(insert);
        return std::nullopt;
      });
  }

  StorageResult<TransferId> insertTransfer(const NewTransfer& transfer) noexcept override
  {
    return guarded(
      [&]
      {
        const db::ledger::LedgerTransfer t{};
        auto created          = (*conn_)(sqlpp::postgresql::insert_into(t)
                                  .set(t.entryId       = s(transfer.entry_id().value()),
                                       t.fromAccountId = s(transfer.from_account_id().value()),
                                       t.toAccountId   = s(transfer.to_account_id().value()),
                                       t.amount        = transfer.amount().value(),
                                       t.groupRef      = textOrNull(transfer.group_ref()))
                                  .returning(t.id));
        const auto* const row = firstRow(created);
        return row ? StorageResult<TransferId>::of(u(row->id.value()))
                   : StorageResult<TransferId>::fail(StorageFault::Failed, "the transfer's INSERT returned no id");
      });
  }

  StorageStatus insertPostings(const std::vector<PostingRow::CPtr>& postings) noexcept override
  {
    if (postings.empty())
    {
      return std::nullopt;
    }
    return guarded(
      [&]() -> StorageStatus
      {
        const db::ledger::LedgerPosting p{};
        auto insert = sqlpp::insert_into(p).columns(p.entryId, p.transferId, p.accountId, p.seq, p.amount, p.balanceAfter);
        for (const auto& posting : postings)
        {
          if (!posting)
          {
            return storageFailure(StorageFault::Failed, "insertPostings: a posting is null");
          }
          insert.values.add(p.entryId      = s(posting->entry_id().value()),
                            p.transferId   = s(posting->transfer_id().value()),
                            p.accountId    = s(posting->account_id().value()),
                            p.seq          = s(posting->seq().value()),
                            p.amount       = posting->amount().value(),
                            p.balanceAfter = posting->balance_after().value());
        }
        (*conn_)(insert);
        return std::nullopt;
      });
  }

  StorageResult<bool> updateAccount(AccountId id, Amount balance, Seq newSeq, Seq expectedSeq) noexcept override
  {
    return guarded(
      [&]
      {
        const db::ledger::LedgerAccount a{};
        return StorageResult<bool>::of(
          (*conn_)(sqlpp::update(a).set(a.balance = balance, a.seq = s(newSeq)).where(a.id == s(id) and a.seq == s(expectedSeq))) == 1);
      });
  }

  StorageStatus closeAccount(AccountId id) noexcept override
  {
    return guarded(
      [&]() -> StorageStatus
      {
        const db::ledger::LedgerAccount a{};
        (*conn_)(sqlpp::update(a)
                   .set(a.status = col(ledger_api::AccountStatus::Closed), a.closedAt = std::chrono::system_clock::now())
                   .where(a.id == s(id) and a.status == col(ledger_api::AccountStatus::Open)));
        return std::nullopt;
      });
  }

  StorageResult<StoredEntry::CPtr> loadEntry(JournalEntryId id) noexcept override
  {
    return guarded(
      [&]
      {
        return loadEntryWith(*conn_, id);
      });
  }

  StorageResult<AccountRow::CPtr> loadAccount(AccountId id) noexcept override
  {
    return guarded(
      [&]
      {
        return accountWhereId(*conn_, id);
      });
  }

  StorageStatus commit() noexcept override
  {
    if (!owned_)
    {
      return storageFailure(StorageFault::Failed, "a joined transaction is committed by its owner");
    }
    done_ = true;
    return execute(*conn_, "COMMIT");
  }

  StorageStatus rollback() noexcept override
  {
    if (!owned_)
    {
      return storageFailure(StorageFault::Failed, "a joined transaction is rolled back by its owner");
    }
    done_ = true;
    return execute(*conn_, "ROLLBACK");
  }

private:
  Lease lease_;
  Conn* conn_;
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
  const std::string all = [&]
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
  const auto up            = all.find("-- migrate:up");
  const auto down          = all.find("-- migrate:down");
  const std::uint64_t from = up == std::string::npos ? 0 : up;
  return execute(conn, std::string(boxpp::slice(all, from, down == std::string::npos ? UINT64_MAX : down - from)));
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
      Lease lease = source();
      return lease.conn ? StorageResult<Lease>::of(std::move(lease)) : StorageResult<Lease>::fail(StorageFault::Failed, "no postgres connection");
    });
}

// fn(conn) on a borrowed connection, guarded.
template<class Fn>
auto withConnection(const ConnectionSource& source, Fn&& fn) noexcept -> decltype(fn(std::declval<Conn&>()))
{
  using Out        = decltype(fn(std::declval<Conn&>()));
  const auto lease = borrow(source);
  if (!lease.ok())
  {
    if constexpr (std::is_same_v<Out, StorageStatus>)
    {
      return lease.failure;
    }
    else
    {
      return Out::fail(*lease.failure);
    }
  }
  return guarded(
    [&]
    {
      return fn(*lease.value.conn);
    });
}
} // namespace

StorageResult<std::unique_ptr<StorageTx>> PostgresStorage::begin() noexcept
{
  using R    = StorageResult<std::unique_ptr<StorageTx>>;
  auto lease = borrow(source_);
  if (!lease.ok())
  {
    return R::fail(*lease.failure);
  }
  if (const auto f = execute(*lease.value.conn, "BEGIN"))
  {
    return R::fail(*f);
  }
  return R::of(std::make_unique<PgTx>(std::move(lease.value)));
}

std::unique_ptr<StorageTx> PostgresStorage::join(Conn& callerConnection) noexcept
{
  return std::make_unique<PgTx>(callerConnection);
}

StorageResult<AccountRow::CPtr> PostgresStorage::findAccount(const AccountKey& key) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return firstModel<AccountRowValidator>(c(sqlpp::select(sqlpp::all_of(a)).from(a).where(keyIs(a, key))), "ledger_account");
                        });
}

StorageResult<AccountRow::CPtr> PostgresStorage::account(AccountId id) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          return accountWhereId(c, id);
                        });
}

StorageResult<std::vector<AccountRow::CPtr>> PostgresStorage::accountsOfOwner(OwnerId owner, const std::vector<AccountType>& types) noexcept
{
  using R = StorageResult<std::vector<AccountRow::CPtr>>;
  if (types.empty())
  {
    return R::of({});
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
      return modelsFrom<AccountRowValidator>(
        c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.ownerId == s(owner) and a.accountType.in(sqlpp::value_list(typeIds))).order_by(a.id.asc())),
        "ledger_account");
    });
}

StorageResult<StoredEntry::CPtr> PostgresStorage::entry(JournalEntryId id) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          return loadEntryWith(c, id);
                        });
}

StorageResult<std::vector<JournalEntryId>> PostgresStorage::entriesByLink(const Link& link) noexcept
{
  using R = StorageResult<std::vector<JournalEntryId>>;
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerJournalEntryLink l{};
                          std::vector<JournalEntryId> out;
                          for (const auto& r :
                               c(sqlpp::select(l.entryId).from(l).where(l.linkType == col(link.type) and l.ref == link.ref).order_by(l.entryId.asc())))
                          {
                            out.push_back(u(r.entryId.value()));
                          }
                          return R::of(std::move(out));
                        });
}

StorageResult<std::optional<JournalEntryId>> PostgresStorage::latestEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept
{
  using R = StorageResult<std::optional<JournalEntryId>>;
  if (accounts.empty())
  {
    return R::of(std::nullopt);
  }
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerPosting p{};
                          const db::ledger::LedgerJournalEntry je{};
                          std::vector<std::int64_t> ids;
                          for (const auto a : accounts)
                          {
                            ids.push_back(s(a));
                          }
                          auto found            = c(sqlpp::select(sqlpp::max(p.entryId).as(latest))
                                           .from(p.join(je).on(je.id == p.entryId))
                                           .where(p.accountId.in(sqlpp::value_list(ids)) and je.journalTemplate == col(templ)));
                          const auto* const row = firstRow(found);
                          return !row || row->latest.is_null() ? R::of(std::nullopt) : R::of(u(row->latest.value()));
                        });
}

StorageResult<std::vector<TransferRow::CPtr>> PostgresStorage::transfersOf(AccountId account, std::uint64_t limit) noexcept
{
  return withConnection(
    source_,
    [&](Conn& c)
    {
      const db::ledger::LedgerTransfer t{};
      return modelsFrom<TransferRowValidator>(
        c(sqlpp::select(sqlpp::all_of(t)).from(t).where(t.fromAccountId == s(account) or t.toAccountId == s(account)).order_by(t.id.asc()).limit(limit)),
        "ledger_transfer");
    });
}

StorageResult<std::vector<AccountRow::CPtr>> PostgresStorage::accountsAfter(AccountId afterId, std::uint64_t limit) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return modelsFrom<AccountRowValidator>(
                            c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id > s(afterId)).order_by(a.id.asc()).limit(limit)), "ledger_account");
                        });
}

StorageResult<std::vector<PostingRow::CPtr>> PostgresStorage::postingsOf(AccountId account, Seq afterSeq) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerPosting p{};
                          return modelsFrom<PostingRowValidator>(
                            c(sqlpp::select(sqlpp::all_of(p)).from(p).where(p.accountId == s(account) and p.seq > s(afterSeq)).order_by(p.seq.asc())),
                            "ledger_posting");
                        });
}

StorageResult<std::vector<StoredEntry::CPtr>> PostgresStorage::entriesAfter(JournalEntryId afterId, std::uint64_t limit) noexcept
{
  using R = StorageResult<std::vector<StoredEntry::CPtr>>;
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerJournalEntry je{};
                          const auto headers = modelsFrom<JournalEntryRowValidator>(
                            c(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.id > s(afterId)).order_by(je.id.asc()).limit(limit)), "ledger_journal_entry");
                          if (!headers.ok())
                          {
                            return R::fail(*headers.failure);
                          }
                          const auto* const first = boxpp::firstOf(headers.value);
                          const auto* const last  = boxpp::lastOf(headers.value);
                          if (!first || !last || !*first || !*last)
                          {
                            return R::of({});
                          }
                          const auto details = loadDetails(c, (*first)->id().value(), (*last)->id().value());
                          if (!details.ok())
                          {
                            return R::fail(*details.failure);
                          }
                          std::vector<StoredEntry::CPtr> out;
                          for (const auto& header : headers.value)
                          {
                            if (!header)
                            {
                              return R::fail(StorageFault::Corrupt, "ledger_journal_entry: a row read as no entry");
                            }
                            const auto entry = storedWith(*header, details.value);
                            if (!entry.ok())
                            {
                              return R::fail(*entry.failure);
                            }
                            out.push_back(entry.value);
                          }
                          return R::of(std::move(out));
                        });
}

StorageResult<std::vector<UnitSum::CPtr>> PostgresStorage::balanceSumsByUnit() noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return modelsFrom<UnitSumValidator>(c(sqlpp::select(a.moneyType, a.currency, sqlpp::sum(a.balance).as(sum))
                                                                  .from(a)
                                                                  .unconditionally()
                                                                  .group_by(a.moneyType, a.currency)
                                                                  .order_by(a.moneyType.asc(), a.currency.asc())),
                                                              "ledger_account (sum by unit)");
                        });
}

StorageResult<std::vector<UnitSum::CPtr>> PostgresStorage::balanceSumsOfType(AccountType type) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return modelsFrom<UnitSumValidator>(c(sqlpp::select(a.moneyType, a.currency, sqlpp::sum(a.balance).as(sum))
                                                                  .from(a)
                                                                  .where(a.accountType == col(type))
                                                                  .group_by(a.moneyType, a.currency)
                                                                  .order_by(a.moneyType.asc(), a.currency.asc())),
                                                              "ledger_account (sum by unit)");
                        });
}

StorageResult<CheckpointRow::CPtr> PostgresStorage::checkpoint(AccountId account) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerReconciliationCheckpoint chk{};
                          return firstModel<CheckpointRowValidator>(c(sqlpp::select(sqlpp::all_of(chk)).from(chk).where(chk.accountId == s(account))),
                                                                    "ledger_reconciliation_checkpoint");
                        });
}

StorageStatus PostgresStorage::saveCheckpoint(const CheckpointRow& verified) noexcept
{
  const AccountId account = verified.account_id().value();
  const Seq seq           = verified.verified_seq().value();
  const Amount balance    = verified.verified_balance().value();
  return withConnection(source_,
                        [&](Conn& c) -> StorageStatus
                        {
                          const db::ledger::LedgerReconciliationCheckpoint chk{};
                          c(sqlpp::postgresql::insert_into(chk)
                              .set(chk.accountId = s(account), chk.verifiedSeq = s(seq), chk.verifiedBalance = balance)
                              .on_conflict(chk.accountId)
                              .do_update(chk.verifiedSeq = s(seq), chk.verifiedBalance = balance, chk.verifiedAt = std::chrono::system_clock::now()));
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
      const auto compare = [&](const std::string& what, const std::map<std::int64_t, std::string>& expected, const std::map<std::int64_t, std::string>& actual)
      {
        for (const auto& [id, v] : expected)
        {
          const auto it = actual.find(id);
          if (it == actual.end())
          {
            diffs.push_back(what + " " + std::to_string(id) + " missing in DB");
          }
          else if (it->second != v)
          {
            diffs.push_back(what + " " + std::to_string(id) + ": DB has '" + it->second + "', code has '" + v + "'");
          }
        }
        for (const auto& [id, v] : actual)
        {
          if (!expected.count(id))
          {
            diffs.push_back(what + " " + std::to_string(id) + " exists only in DB");
          }
        }
      };

      const auto ownerTypes = [&]
      {
        std::map<std::int64_t, std::string> m;
        for (const auto& [id, d] : catalog.ownerTypes())
        {
          m.insert_or_assign(col(id), d.code + "|" + (d.hasOwnerId ? "1" : "0"));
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

      const auto refTypes = [&]
      {
        std::map<std::int64_t, std::string> m;
        for (const auto& [id, d] : catalog.refTypes())
        {
          m.insert_or_assign(col(id), d.code);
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

      const auto linkTypes = [&]
      {
        std::map<std::int64_t, std::string> m;
        for (const auto& [id, d] : catalog.linkTypes())
        {
          m.insert_or_assign(col(id), d.code);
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

      const auto accountTypes = [&]
      {
        std::map<std::int64_t, std::string> m;
        for (const auto& [id, d] : catalog.accountTypes())
        {
          m.insert_or_assign(col(id),
                             d.code + "|" + std::to_string(col(d.ownerType)) + "|" + (d.refType ? std::to_string(col(*d.refType)) : "NULL") + "|" +
                               (d.allowNegative ? "1" : "0") + "|" + d.notes);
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
