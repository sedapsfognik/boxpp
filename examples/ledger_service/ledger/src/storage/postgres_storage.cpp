#include "ledger/storage/postgres_storage.h"

#include "ledger/storage/rows.h"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "db/ledger.h"

#include <chrono>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>

#include <boxpp/safe.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

#include <type_traits>

namespace ledger::pg
{

namespace
{

SQLPP_ALIAS_PROVIDER(total)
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

// An enum as the integer column stores it, and back. A number the spec's enum doesn't have is a
// row the engine can't read: nullopt, and the call fails.
template<class E>
std::int64_t col(E e) noexcept
{
  return static_cast<std::int64_t>(ledger_api::toInt(e));
}

template<class E>
std::optional<E> enumFrom(std::int64_t v) noexcept
{
  using U = std::underlying_type_t<E>;
  if (v < 0 || static_cast<std::uint64_t>(v) > static_cast<std::uint64_t>(std::numeric_limits<U>::max()))
  {
    return std::nullopt;
  }
  return ledger_api::fromInt<E>(static_cast<U>(v));
}

sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<std::string>& v)
{
  return v ? sqlpp::value_or_null(*v) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null);
}

sqlpp::value_or_null_t<sqlpp::integer> idOrNull(const std::optional<std::uint64_t>& v)
{
  return v ? sqlpp::value_or_null(s(*v)) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null);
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

auto keyIs(const db::ledger::LedgerAccount& a, const AccountKey& k)
{
  return a.typeId == col(k.type) and a.ownerId == s(k.owner) and a.moneyType == col(k.unit.moneyType) and a.currency == col(k.unit.currency) and a.ref == k.ref;
}

std::optional<Unit> unitFrom(std::int64_t moneyType, std::int64_t currency) noexcept
{
  const auto m = enumFrom<MoneyType>(moneyType);
  const auto c = enumFrom<Currency>(currency);
  return m && c ? std::optional<Unit>(Unit{
                    .moneyType = *m,
                    .currency  = *c,
                  })
                : std::nullopt;
}

template<class Row>
StorageResult<AccountRecord> accountFrom(const Row& r)
{
  const auto type = enumFrom<AccountType>(r.typeId.value());
  const auto unit = unitFrom(r.moneyType.value(), r.currency.value());
  if (!type || !unit)
  {
    return StorageResult<AccountRecord>::fail(StorageFault::Corrupt,
                                              "ledger account " + std::to_string(r.id.value()) + " has a type or unit the enums don't know");
  }
  return StorageResult<AccountRecord>::of(AccountRecord{
    .id = u(r.id.value()),
    .key =
      AccountKey{
        .type  = *type,
        .owner = u(r.ownerId.value()),
        .unit  = *unit,
        .ref   = r.ref.value(),
      },
    .balance = r.balance.value(),
    .seq     = u(r.seq.value()),
    .open    = r.status.value() == "open",
  });
}

// A journal entry row's header: everything but its id, links, transfers and postings.
template<class Row>
StorageResult<NewJournalEntry> headerFrom(const Row& r)
{
  using R              = StorageResult<NewJournalEntry>;
  const auto templ     = enumFrom<JournalTemplate>(r.templateId.value());
  const auto reason    = enumFrom<UpdateBalanceReason>(r.reasonId.value());
  const auto version   = r.templateVersion.value();
  const bool versionOk = version >= 0 && static_cast<std::uint64_t>(version) <= static_cast<std::uint64_t>(std::numeric_limits<TemplateVersion>::max());
  if (!templ || !reason || !versionOk)
  {
    return R::fail(StorageFault::Corrupt, "journal entry " + std::to_string(r.id.value()) + " has a template, version or reason the enums don't know");
  }
  const auto text = [](const auto& field)
  {
    return field.is_null() ? std::nullopt : std::optional<std::string>(field.value());
  };
  return R::of(NewJournalEntry{
    .templ =
      TemplateRef{
        .id      = *templ,
        .version = static_cast<TemplateVersion>(version),
      },
    .reason         = *reason,
    .service        = r.service.value(),
    .idempotencyKey = text(r.idempotencyKey),
    .requestHash    = r.requestHash.value(),
    .metadataJson   = text(r.metadata),
    .reverses       = r.reversesJournalEntryId.is_null() ? std::nullopt : std::optional<JournalEntryId>(u(r.reversesJournalEntryId.value())),
    .actor          = text(r.actor),
    .comment        = text(r.comment),
  });
}

template<class Row>
StorageResult<JournalEntryRecord> entryFrom(const Row& r)
{
  using R           = StorageResult<JournalEntryRecord>;
  const auto header = headerFrom(r);
  if (!header.ok())
  {
    return R::fail(*header.failure);
  }
  const NewJournalEntry& h = header.value;
  return R::of(JournalEntryRecord{
    .id             = u(r.id.value()),
    .templ          = h.templ,
    .reason         = h.reason,
    .service        = h.service,
    .idempotencyKey = h.idempotencyKey,
    .requestHash    = h.requestHash,
    .metadataJson   = h.metadataJson,
    .reverses       = h.reverses,
    .actor          = h.actor,
    .comment        = h.comment,
    .links          = {},
    .transfers      = {},
    .postings       = {},
  });
}

StorageResult<std::optional<AccountRecord>> accountWhereId(Conn& c, AccountId id)
{
  using R = StorageResult<std::optional<AccountRecord>>;
  const db::ledger::LedgerAccount a{};
  auto rows             = c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id == s(id)));
  const auto* const row = firstRow(rows);
  if (!row)
  {
    return R::of(std::nullopt);
  }
  const auto acc = accountFrom(*row);
  return acc.ok() ? R::of(acc.value) : R::fail(*acc.failure);
}

// A record read, or none, as its model, or nullptr. A row that breaks its model is Corrupt.
StorageResult<AccountRow::CPtr> accountModel(const StorageResult<std::optional<AccountRecord>>& read) noexcept
{
  using R = StorageResult<AccountRow::CPtr>;
  if (!read.ok())
  {
    return R::fail(*read.failure);
  }
  if (!read.value)
  {
    return R::of(nullptr);
  }
  return stored(rows::account(*read.value));
}

StorageResult<StoredEntry::CPtr> entryModel(const StorageResult<std::optional<JournalEntryRecord>>& read) noexcept
{
  using R = StorageResult<StoredEntry::CPtr>;
  if (!read.ok())
  {
    return R::fail(*read.failure);
  }
  if (!read.value)
  {
    return R::of(nullptr);
  }
  return stored(rows::storedEntry(*read.value));
}

// Loads links, transfers and postings of the entries with ids in [lo, hi] into `byId`.
StorageStatus loadDetails(Conn& c, std::map<JournalEntryId, JournalEntryRecord*>& byId, JournalEntryId lo, JournalEntryId hi)
{
  const db::ledger::LedgerJournalEntryLink l{};
  for (const auto& r : c(sqlpp::select(l.journalEntryId, l.linkTypeId, l.ref)
                           .from(l)
                           .where(l.journalEntryId >= s(lo) and l.journalEntryId <= s(hi))
                           .order_by(l.journalEntryId.asc(), l.linkTypeId.asc(), l.ref.asc())))
  {
    const auto it = byId.find(u(r.journalEntryId.value()));
    if (it == byId.end())
    {
      continue;
    }
    const auto type = enumFrom<LinkType>(r.linkTypeId.value());
    if (!type)
    {
      return storageFailure(StorageFault::Corrupt, "a link of journal entry " + std::to_string(it->first) + " has a link type the enums don't know");
    }
    it->second->links.push_back(Link{
      .type = *type,
      .ref  = r.ref.value(),
    });
  }
  const db::ledger::LedgerTransfer t{};
  for (const auto& r : c(sqlpp::select(t.journalEntryId, t.id, t.fromAccountId, t.toAccountId, t.amount, t.groupRef)
                           .from(t)
                           .where(t.journalEntryId >= s(lo) and t.journalEntryId <= s(hi))
                           .order_by(t.id.asc())))
  {
    const auto it = byId.find(u(r.journalEntryId.value()));
    if (it == byId.end())
    {
      continue;
    }
    it->second->transfers.push_back(TransferRecord{
      .id       = u(r.id.value()),
      .entryId  = u(r.journalEntryId.value()),
      .fromId   = u(r.fromAccountId.value()),
      .toId     = u(r.toAccountId.value()),
      .amount   = r.amount.value(),
      .groupRef = r.groupRef.is_null() ? std::nullopt : std::optional<std::string>(r.groupRef.value()),
    });
  }
  const db::ledger::LedgerPosting p{};
  for (const auto& r : c(sqlpp::select(p.journalEntryId, p.accountId, p.transferId, p.seq, p.amount, p.balanceAfter)
                           .from(p)
                           .where(p.journalEntryId >= s(lo) and p.journalEntryId <= s(hi))
                           .order_by(p.id.asc())))
  {
    const auto it = byId.find(u(r.journalEntryId.value()));
    if (it == byId.end())
    {
      continue;
    }
    it->second->postings.push_back(PostingRecord{
      .accountId    = u(r.accountId.value()),
      .transferId   = u(r.transferId.value()),
      .entryId      = u(r.journalEntryId.value()),
      .seq          = u(r.seq.value()),
      .amount       = r.amount.value(),
      .balanceAfter = r.balanceAfter.value(),
    });
  }
  return std::nullopt;
}

StorageResult<std::optional<JournalEntryRecord>> loadEntryWith(Conn& c, JournalEntryId id)
{
  using R = StorageResult<std::optional<JournalEntryRecord>>;
  const db::ledger::LedgerJournalEntry je{};
  auto rows             = c(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.id == s(id)));
  const auto* const row = firstRow(rows);
  if (!row)
  {
    return R::of(std::nullopt);
  }
  auto e = entryFrom(*row);
  if (!e.ok())
  {
    return R::fail(*e.failure);
  }
  std::map<JournalEntryId, JournalEntryRecord*> byId{{e.value.id, &e.value}};
  if (const auto f = loadDetails(c, byId, id, id))
  {
    return R::fail(*f);
  }
  return R::of(std::move(e.value));
}

// Rows → records, failing on the first one the enums can't read.
template<class Rows, class Record, class Convert>
StorageStatus collect(Rows&& rows, std::vector<Record>& out, Convert convert)
{
  for (const auto& r : rows)
  {
    auto rec = convert(r);
    if (!rec.ok())
    {
      return *rec.failure;
    }
    out.push_back(std::move(rec.value));
  }
  return std::nullopt;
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
        auto created =
          (*conn_)(sqlpp::postgresql::insert_into(a)
                     .set(a.typeId = col(k.type), a.ownerId = s(k.owner), a.moneyType = col(k.unit.moneyType), a.currency = col(k.unit.currency), a.ref = k.ref)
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
        std::vector<AccountRecord> out;
        const auto f = collect((*conn_)(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id.in(sqlpp::value_list(ids))).order_by(a.id.asc()).for_update()),
                               out,
                               [](const auto& r)
                               {
                                 return accountFrom(r);
                               });
        return f ? R::fail(*f) : stored(rows::all<AccountRow::CPtr>(out, rows::account));
      });
  }

  StorageResult<JournalEntryRow::CPtr> findByIdempotencyKey(const std::string& key) noexcept override
  {
    using R = StorageResult<JournalEntryRow::CPtr>;
    return guarded(
      [&]
      {
        const db::ledger::LedgerJournalEntry je{};
        auto found            = (*conn_)(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.idempotencyKey == key).for_update());
        const auto* const row = firstRow(found);
        if (!row)
        {
          return R::of(nullptr);
        }
        const auto header = headerFrom(*row);
        return header.ok() ? stored(rows::journalEntry(u(row->id.value()), header.value)) : R::fail(*header.failure);
      });
  }

  StorageResult<std::optional<JournalEntryId>> findReversalOf(JournalEntryId id) noexcept override
  {
    using R = StorageResult<std::optional<JournalEntryId>>;
    return guarded(
      [&]
      {
        const db::ledger::LedgerJournalEntry je{};
        auto rows             = (*conn_)(sqlpp::select(je.id).from(je).where(je.reversesJournalEntryId == s(id)).for_update());
        const auto* const row = firstRow(rows);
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
        for (const auto& r : (*conn_)(sqlpp::select(l.journalEntryId)
                                        .from(l)
                                        .where(l.linkTypeId == col(link.type) and l.ref == link.ref)
                                        .order_by(l.journalEntryId.asc())
                                        .for_update()))
        {
          out.push_back(u(r.journalEntryId.value()));
        }
        return R::of(std::move(out));
      });
  }

  StorageResult<JournalEntryId> insertEntry(const NewEntry& entry) noexcept override
  {
    using R      = StorageResult<JournalEntryId>;
    const auto e = rows::raw(entry);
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
        auto rows             = (*conn_)(sqlpp::postgresql::insert_into(je)
                               .set(je.templateId             = col(e.templ.id),
                                    je.templateVersion        = static_cast<std::int64_t>(e.templ.version),
                                    je.reasonId               = col(e.reason),
                                    je.service                = e.service,
                                    je.idempotencyKey         = textOrNull(e.idempotencyKey),
                                    je.requestHash            = e.requestHash,
                                    je.metadata               = textOrNull(e.metadataJson),
                                    je.reversesJournalEntryId = idOrNull(e.reverses),
                                    je.actor                  = textOrNull(e.actor),
                                    je.comment                = textOrNull(e.comment))
                               .returning(je.id));
        const auto* const row = firstRow(rows);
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
        auto insert = sqlpp::insert_into(l).columns(l.journalEntryId, l.linkTypeId, l.ref);
        for (const auto& link : links)
        {
          insert.values.add(l.journalEntryId = s(entry), l.linkTypeId = col(link.type), l.ref = link.ref);
        }
        (*conn_)(insert);
        return std::nullopt;
      });
  }

  StorageResult<TransferId> insertTransfer(const NewTransfer& transfer) noexcept override
  {
    const auto record = rows::raw(transfer);
    return guarded(
      [&]
      {
        const db::ledger::LedgerTransfer t{};
        auto rows             = (*conn_)(sqlpp::postgresql::insert_into(t)
                               .set(t.journalEntryId = s(record.entryId),
                                    t.fromAccountId  = s(record.fromId),
                                    t.toAccountId    = s(record.toId),
                                    t.amount         = record.amount,
                                    t.groupRef       = textOrNull(record.groupRef))
                               .returning(t.id));
        const auto* const row = firstRow(rows);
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
        auto insert = sqlpp::insert_into(p).columns(p.journalEntryId, p.transferId, p.accountId, p.seq, p.amount, p.balanceAfter);
        for (const auto& posting : postings)
        {
          if (!posting)
          {
            return storageFailure(StorageFault::Failed, "insertPostings: a posting is null");
          }
          const auto r = rows::raw(*posting);
          insert.values.add(p.journalEntryId = s(r.entryId),
                            p.transferId     = s(r.transferId),
                            p.accountId      = s(r.accountId),
                            p.seq            = s(r.seq),
                            p.amount         = r.amount,
                            p.balanceAfter   = r.balanceAfter);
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
        (*conn_)(sqlpp::update(a).set(a.status = "closed", a.closedAt = std::chrono::system_clock::now()).where(a.id == s(id) and a.status == "open"));
        return std::nullopt;
      });
  }

  StorageResult<StoredEntry::CPtr> loadEntry(JournalEntryId id) noexcept override
  {
    return entryModel(guarded(
      [&]
      {
        return loadEntryWith(*conn_, id);
      }));
  }

  StorageResult<AccountRow::CPtr> loadAccount(AccountId id) noexcept override
  {
    return accountModel(guarded(
      [&]
      {
        return accountWhereId(*conn_, id);
      }));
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
  using R = StorageResult<std::optional<AccountRecord>>;
  return accountModel(withConnection(source_,
                                     [&](Conn& c)
                                     {
                                       const db::ledger::LedgerAccount a{};
                                       auto rows             = c(sqlpp::select(sqlpp::all_of(a)).from(a).where(keyIs(a, key)));
                                       const auto* const row = firstRow(rows);
                                       if (!row)
                                       {
                                         return R::of(std::nullopt);
                                       }
                                       const auto acc = accountFrom(*row);
                                       return acc.ok() ? R::of(acc.value) : R::fail(*acc.failure);
                                     }));
}

StorageResult<AccountRow::CPtr> PostgresStorage::account(AccountId id) noexcept
{
  return accountModel(withConnection(source_,
                                     [&](Conn& c)
                                     {
                                       return accountWhereId(c, id);
                                     }));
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
      std::vector<AccountRecord> out;
      const auto f =
        collect(c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.ownerId == s(owner) and a.typeId.in(sqlpp::value_list(typeIds))).order_by(a.id.asc())),
                out,
                [](const auto& r)
                {
                  return accountFrom(r);
                });
      return f ? R::fail(*f) : stored(rows::all<AccountRow::CPtr>(out, rows::account));
    });
}

StorageResult<StoredEntry::CPtr> PostgresStorage::entry(JournalEntryId id) noexcept
{
  return entryModel(withConnection(source_,
                                   [&](Conn& c)
                                   {
                                     return loadEntryWith(c, id);
                                   }));
}

StorageResult<std::vector<JournalEntryId>> PostgresStorage::entriesByLink(const Link& link) noexcept
{
  using R = StorageResult<std::vector<JournalEntryId>>;
  return withConnection(
    source_,
    [&](Conn& c)
    {
      const db::ledger::LedgerJournalEntryLink l{};
      std::vector<JournalEntryId> out;
      for (const auto& r :
           c(sqlpp::select(l.journalEntryId).from(l).where(l.linkTypeId == col(link.type) and l.ref == link.ref).order_by(l.journalEntryId.asc())))
      {
        out.push_back(u(r.journalEntryId.value()));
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
                          auto rows             = c(sqlpp::select(sqlpp::max(p.journalEntryId).as(latest))
                                          .from(p.join(je).on(je.id == p.journalEntryId))
                                          .where(p.accountId.in(sqlpp::value_list(ids)) and je.templateId == col(templ)));
                          const auto* const row = firstRow(rows);
                          return !row || row->latest.is_null() ? R::of(std::nullopt) : R::of(u(row->latest.value()));
                        });
}

StorageResult<std::vector<TransferRow::CPtr>> PostgresStorage::transfersOf(AccountId account, std::uint64_t limit) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerTransfer t{};
                          std::vector<TransferRecord> out;
                          for (const auto& r : c(sqlpp::select(t.id, t.journalEntryId, t.fromAccountId, t.toAccountId, t.amount, t.groupRef)
                                                   .from(t)
                                                   .where(t.fromAccountId == s(account) or t.toAccountId == s(account))
                                                   .order_by(t.id.asc())
                                                   .limit(limit)))
                          {
                            out.push_back(TransferRecord{
                              .id       = u(r.id.value()),
                              .entryId  = u(r.journalEntryId.value()),
                              .fromId   = u(r.fromAccountId.value()),
                              .toId     = u(r.toAccountId.value()),
                              .amount   = r.amount.value(),
                              .groupRef = r.groupRef.is_null() ? std::nullopt : std::optional<std::string>(r.groupRef.value()),
                            });
                          }
                          return stored(rows::all<TransferRow::CPtr>(out, rows::transfer));
                        });
}

StorageResult<std::vector<AccountRow::CPtr>> PostgresStorage::accountsAfter(AccountId afterId, std::uint64_t limit) noexcept
{
  using R = StorageResult<std::vector<AccountRow::CPtr>>;
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          std::vector<AccountRecord> out;
                          const auto f = collect(c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id > s(afterId)).order_by(a.id.asc()).limit(limit)),
                                                 out,
                                                 [](const auto& r)
                                                 {
                                                   return accountFrom(r);
                                                 });
                          return f ? R::fail(*f) : stored(rows::all<AccountRow::CPtr>(out, rows::account));
                        });
}

StorageResult<std::vector<PostingRow::CPtr>> PostgresStorage::postingsOf(AccountId account, Seq afterSeq) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerPosting p{};
                          std::vector<PostingRecord> out;
                          for (const auto& r : c(sqlpp::select(p.accountId, p.transferId, p.journalEntryId, p.seq, p.amount, p.balanceAfter)
                                                   .from(p)
                                                   .where(p.accountId == s(account) and p.seq > s(afterSeq))
                                                   .order_by(p.seq.asc())))
                          {
                            out.push_back(PostingRecord{
                              .accountId    = u(r.accountId.value()),
                              .transferId   = u(r.transferId.value()),
                              .entryId      = u(r.journalEntryId.value()),
                              .seq          = u(r.seq.value()),
                              .amount       = r.amount.value(),
                              .balanceAfter = r.balanceAfter.value(),
                            });
                          }
                          return stored(rows::all<PostingRow::CPtr>(out, rows::posting));
                        });
}

StorageResult<std::vector<StoredEntry::CPtr>> PostgresStorage::entriesAfter(JournalEntryId afterId, std::uint64_t limit) noexcept
{
  using R = StorageResult<std::vector<StoredEntry::CPtr>>;
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerJournalEntry je{};
                          std::vector<JournalEntryRecord> out;
                          if (const auto f = collect(c(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.id > s(afterId)).order_by(je.id.asc()).limit(limit)),
                                                     out,
                                                     [](const auto& r)
                                                     {
                                                       return entryFrom(r);
                                                     }))
                          {
                            return R::fail(*f);
                          }
                          const auto* const first = boxpp::firstOf(out);
                          const auto* const last  = boxpp::lastOf(out);
                          if (!first || !last)
                          {
                            return R::of({});
                          }
                          const JournalEntryId lo = first->id;
                          const JournalEntryId hi = last->id;
                          std::map<JournalEntryId, JournalEntryRecord*> byId;
                          for (auto& e : out)
                          {
                            byId.emplace(e.id, &e);
                          }
                          const auto f = loadDetails(c, byId, lo, hi);
                          return f ? R::fail(*f) : stored(rows::all<StoredEntry::CPtr>(out, rows::storedEntry));
                        });
}

namespace
{
template<class Rows>
StorageResult<std::vector<UnitSum::CPtr>> unitSums(Rows&& sums)
{
  using R = StorageResult<std::vector<UnitSum::CPtr>>;
  std::vector<UnitSum::CPtr> out;
  for (const auto& r : sums)
  {
    const auto unit = unitFrom(r.moneyType.value(), r.currency.value());
    if (!unit)
    {
      return R::fail(StorageFault::Corrupt, "a ledger account has a unit the enums don't know");
    }
    auto sum = stored(rows::unitSum(*unit, r.total.value()));
    if (!sum.ok())
    {
      return R::fail(*sum.failure);
    }
    out.push_back(std::move(sum.value));
  }
  return R::of(std::move(out));
}
} // namespace

StorageResult<std::vector<UnitSum::CPtr>> PostgresStorage::balanceSumsByUnit() noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return unitSums(c(sqlpp::select(a.moneyType, a.currency, sqlpp::sum(a.balance).as(total))
                                              .from(a)
                                              .unconditionally()
                                              .group_by(a.moneyType, a.currency)
                                              .order_by(a.moneyType.asc(), a.currency.asc())));
                        });
}

StorageResult<std::vector<UnitSum::CPtr>> PostgresStorage::balanceSumsOfType(AccountType type) noexcept
{
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerAccount a{};
                          return unitSums(c(sqlpp::select(a.moneyType, a.currency, sqlpp::sum(a.balance).as(total))
                                              .from(a)
                                              .where(a.typeId == col(type))
                                              .group_by(a.moneyType, a.currency)
                                              .order_by(a.moneyType.asc(), a.currency.asc())));
                        });
}

StorageResult<CheckpointRow::CPtr> PostgresStorage::checkpoint(AccountId account) noexcept
{
  using R = StorageResult<CheckpointRow::CPtr>;
  return withConnection(source_,
                        [&](Conn& c)
                        {
                          const db::ledger::LedgerReconciliationCheckpoint chk{};
                          auto rows             = c(sqlpp::select(chk.verifiedSeq, chk.verifiedBalance).from(chk).where(chk.accountId == s(account)));
                          const auto* const row = firstRow(rows);
                          return !row ? R::of(nullptr) : stored(rows::checkpoint(account, u(row->verifiedSeq.value()), row->verifiedBalance.value()));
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
