#include "ledger/storage/postgres_storage.h"

#include "ledger/core/errors.h"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "db/ledger.h"

#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

#include <chrono>
#include <fstream>
#include <map>
#include <sstream>

namespace ledger::pg
{

namespace
{

SQLPP_ALIAS_PROVIDER(total)
SQLPP_ALIAS_PROVIDER(latest)

using Conn = sqlpp::postgresql::connection;

// Row ids and catalog ids are unsigned in the engine and BIGINT/INTEGER in PostgreSQL.
std::int64_t s(std::uint64_t v)
{
  return static_cast<std::int64_t>(v);
}
std::uint64_t u(std::int64_t v)
{
  return static_cast<std::uint64_t>(v);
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
bool retryable(const std::string& message)
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos ||
         message.find("lock timeout") != std::string::npos;
}

// Runs fn(); a database error becomes the ledger's StorageError family.
template<class Fn>
auto guarded(Fn&& fn) -> decltype(fn())
{
  try
  {
    return fn();
  }
  catch (const StorageError&)
  {
    throw;
  }
  catch (const sqlpp::postgresql::unique_violation& e)
  {
    throw DuplicateEntryError(e.what());
  }
  catch (const sqlpp::postgresql::broken_connection& e)
  {
    throw StorageError(std::string("postgres connection: ") + e.what());
  }
  catch (const sqlpp::postgresql::sql_error& e)
  {
    if (retryable(e.what()))
      throw RetryableError(e.what());
    throw StorageError(e.what());
  }
  catch (const sqlpp::exception& e)
  {
    throw StorageError(e.what());
  }
}

auto keyIs(const db::ledger::LedgerAccount& a, const AccountKey& k)
{
  return a.typeId == static_cast<std::int64_t>(k.type) and a.ownerId == s(k.owner) and a.moneyType == static_cast<std::int64_t>(k.unit.moneyType) and
         a.currency == static_cast<std::int64_t>(k.unit.currency) and a.ref == k.ref;
}

template<class Row>
AccountRecord accountFrom(const Row& r)
{
  AccountRecord a;
  a.id                 = u(r.id.value());
  a.key.type           = static_cast<AccountTypeId>(r.typeId.value());
  a.key.owner          = u(r.ownerId.value());
  a.key.unit.moneyType = static_cast<MoneyType>(r.moneyType.value());
  a.key.unit.currency  = static_cast<Currency>(r.currency.value());
  a.key.ref            = r.ref.value();
  a.balance            = r.balance.value();
  a.seq                = u(r.seq.value());
  a.open               = r.status.value() == "open";
  return a;
}

template<class Row>
JournalEntryRecord entryFrom(const Row& r)
{
  JournalEntryRecord e;
  e.id            = u(r.id.value());
  e.templ.id      = static_cast<TemplateId>(r.templateId.value());
  e.templ.version = static_cast<TemplateVersion>(r.templateVersion.value());
  e.reason        = static_cast<ReasonCode>(r.reasonId.value());
  e.service       = r.service.value();
  if (!r.idempotencyKey.is_null())
    e.idempotencyKey = r.idempotencyKey.value();
  e.requestHash = r.requestHash.value();
  if (!r.metadata.is_null())
    e.metadataJson = r.metadata.value();
  if (!r.reversesJournalEntryId.is_null())
    e.reverses = u(r.reversesJournalEntryId.value());
  if (!r.actor.is_null())
    e.actor = r.actor.value();
  if (!r.comment.is_null())
    e.comment = r.comment.value();
  return e;
}

std::optional<AccountRecord> accountWhereId(Conn& c, AccountId id)
{
  const db::ledger::LedgerAccount a{};
  auto rows = c(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id == s(id)));
  if (rows.empty())
    return std::nullopt;
  return accountFrom(rows.front());
}

// Loads links, transfers and postings of the entries with ids in [lo, hi] into `byId`.
void loadDetails(Conn& c, std::map<JournalEntryId, JournalEntryRecord*>& byId, JournalEntryId lo, JournalEntryId hi)
{
  const db::ledger::LedgerJournalEntryLink l{};
  for (const auto& r : c(sqlpp::select(l.journalEntryId, l.linkKindId, l.ref)
                           .from(l)
                           .where(l.journalEntryId >= s(lo) and l.journalEntryId <= s(hi))
                           .order_by(l.journalEntryId.asc(), l.linkKindId.asc(), l.ref.asc())))
  {
    auto it = byId.find(u(r.journalEntryId.value()));
    if (it != byId.end())
      it->second->links.push_back(Link{ static_cast<LinkKindId>(r.linkKindId.value()), r.ref.value() });
  }
  const db::ledger::LedgerTransfer t{};
  for (const auto& r : c(sqlpp::select(t.journalEntryId, t.id, t.fromAccountId, t.toAccountId, t.amount, t.groupRef)
                           .from(t)
                           .where(t.journalEntryId >= s(lo) and t.journalEntryId <= s(hi))
                           .order_by(t.id.asc())))
  {
    auto it = byId.find(u(r.journalEntryId.value()));
    if (it == byId.end())
      continue;
    std::optional<std::string> group;
    if (!r.groupRef.is_null())
      group = r.groupRef.value();
    it->second->transfers.push_back(TransferRecord{ u(r.id.value()), u(r.fromAccountId.value()), u(r.toAccountId.value()), r.amount.value(), group });
  }
  const db::ledger::LedgerPosting p{};
  for (const auto& r : c(sqlpp::select(p.journalEntryId, p.accountId, p.transferId, p.seq, p.amount, p.balanceAfter)
                           .from(p)
                           .where(p.journalEntryId >= s(lo) and p.journalEntryId <= s(hi))
                           .order_by(p.id.asc())))
  {
    auto it = byId.find(u(r.journalEntryId.value()));
    if (it == byId.end())
      continue;
    it->second->postings.push_back(PostingRecord{ u(r.accountId.value()), u(r.transferId.value()), u(r.journalEntryId.value()), u(r.seq.value()),
                                                  r.amount.value(), r.balanceAfter.value() });
  }
}

std::optional<JournalEntryRecord> loadEntryWith(Conn& c, JournalEntryId id)
{
  const db::ledger::LedgerJournalEntry je{};
  auto rows = c(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.id == s(id)));
  if (rows.empty())
    return std::nullopt;
  JournalEntryRecord e = entryFrom(rows.front());
  std::map<JournalEntryId, JournalEntryRecord*> byId{ { e.id, &e } };
  loadDetails(c, byId, id, id);
  return e;
}

class PgTx final : public StorageTx
{
public:
  // Owned: a borrowed connection, transaction started here.
  explicit PgTx(Lease lease) : lease_(std::move(lease)), conn_(lease_.conn), owned_(true)
  {
    execute(*conn_, "BEGIN");
  }
  // Joined: the caller's connection and transaction.
  explicit PgTx(Conn& conn) : conn_(&conn), owned_(false)
  {
  }

  ~PgTx() override
  {
    if (owned_ && !done_)
    {
      try
      {
        conn_->execute("ROLLBACK");
      }
      catch (...)
      {
      }
    }
  }

  AccountId resolveAccount(const AccountKey& k) override
  {
    return guarded(
      [&]() -> AccountId
      {
        const db::ledger::LedgerAccount a{};
        auto found = (*conn_)(sqlpp::select(a.id).from(a).where(keyIs(a, k)));
        if (!found.empty())
          return u(found.front().id.value());
        // A concurrent first posting may create the same account: whoever loses the race reads
        // the winner's row (ON CONFLICT waits for the winner's commit).
        auto created = (*conn_)(sqlpp::postgresql::insert_into(a)
                                  .set(a.typeId    = static_cast<std::int64_t>(k.type),
                                       a.ownerId   = s(k.owner),
                                       a.moneyType = static_cast<std::int64_t>(k.unit.moneyType),
                                       a.currency  = static_cast<std::int64_t>(k.unit.currency),
                                       a.ref       = k.ref)
                                  .on_conflict()
                                  .do_nothing()
                                  .returning(a.id));
        if (!created.empty())
          return u(created.front().id.value());
        auto again = (*conn_)(sqlpp::select(a.id).from(a).where(keyIs(a, k)));
        if (again.empty())
          throw StorageError("ledger account " + k.toString() + " neither created nor found");
        return u(again.front().id.value());
      });
  }

  std::vector<AccountState> lockAccounts(const std::vector<AccountId>& sortedIds) override
  {
    if (sortedIds.empty())
      return {};
    return guarded(
      [&]
      {
        const db::ledger::LedgerAccount a{};
        std::vector<std::int64_t> ids;
        for (auto id : sortedIds)
          ids.push_back(s(id));
        std::vector<AccountState> out;
        for (const auto& r : (*conn_)(
               sqlpp::select(a.id, a.balance, a.seq, a.status).from(a).where(a.id.in(sqlpp::value_list(ids))).order_by(a.id.asc()).for_update()))
        {
          out.push_back(AccountState{ u(r.id.value()), r.balance.value(), u(r.seq.value()), r.status.value() == "open", true });
        }
        return out;
      });
  }

  std::optional<ExistingEntry> findByIdempotencyKey(const std::string& key) override
  {
    return guarded(
      [&]() -> std::optional<ExistingEntry>
      {
        const db::ledger::LedgerJournalEntry je{};
        auto rows = (*conn_)(sqlpp::select(je.id, je.requestHash).from(je).where(je.idempotencyKey == key).for_update());
        if (rows.empty())
          return std::nullopt;
        return ExistingEntry{ u(rows.front().id.value()), rows.front().requestHash.value() };
      });
  }

  std::optional<JournalEntryId> findReversalOf(JournalEntryId id) override
  {
    return guarded(
      [&]() -> std::optional<JournalEntryId>
      {
        const db::ledger::LedgerJournalEntry je{};
        auto rows = (*conn_)(sqlpp::select(je.id).from(je).where(je.reversesJournalEntryId == s(id)).for_update());
        if (rows.empty())
          return std::nullopt;
        return u(rows.front().id.value());
      });
  }

  JournalEntryId insertEntry(const NewJournalEntry& e) override
  {
    // In PostgreSQL a failed statement aborts the whole transaction, but the engine still reads
    // after a duplicate key (to answer AlreadyPosted / IdempotencyConflict): the insert runs in a
    // savepoint, so only the insert is undone.
    execute(*conn_, "SAVEPOINT ledger_entry");
    try
    {
      const db::ledger::LedgerJournalEntry je{};
      auto rows = (*conn_)(sqlpp::postgresql::insert_into(je)
                             .set(je.templateId             = static_cast<std::int64_t>(e.templ.id),
                                  je.templateVersion        = static_cast<std::int64_t>(e.templ.version),
                                  je.reasonId               = static_cast<std::int64_t>(e.reason),
                                  je.service                = e.service,
                                  je.idempotencyKey         = textOrNull(e.idempotencyKey),
                                  je.requestHash            = e.requestHash,
                                  je.metadata               = textOrNull(e.metadataJson),
                                  je.reversesJournalEntryId = idOrNull(e.reverses),
                                  je.actor                  = textOrNull(e.actor),
                                  je.comment                = textOrNull(e.comment))
                             .returning(je.id));
      execute(*conn_, "RELEASE SAVEPOINT ledger_entry");
      return u(rows.front().id.value());
    }
    catch (const sqlpp::postgresql::unique_violation& ex)
    {
      execute(*conn_, "ROLLBACK TO SAVEPOINT ledger_entry");
      throw DuplicateEntryError(ex.what());
    }
    catch (...)
    {
      // Any other failure: the transaction is lost anyway; report it as the storage error it is.
      guarded([] { throw; });
      throw;
    }
  }

  void insertLinks(JournalEntryId entry, const std::vector<Link>& links) override
  {
    if (links.empty())
      return;
    guarded(
      [&]
      {
        const db::ledger::LedgerJournalEntryLink l{};
        auto insert = sqlpp::insert_into(l).columns(l.journalEntryId, l.linkKindId, l.ref);
        for (const auto& link : links)
          insert.values.add(l.journalEntryId = s(entry), l.linkKindId = static_cast<std::int64_t>(link.kind), l.ref = link.ref);
        (*conn_)(insert);
      });
  }

  TransferId insertTransfer(JournalEntryId entry, AccountId from, AccountId to, Amount amount, const std::optional<std::string>& groupRef) override
  {
    return guarded(
      [&]() -> TransferId
      {
        const db::ledger::LedgerTransfer t{};
        auto rows = (*conn_)(sqlpp::postgresql::insert_into(t)
                               .set(t.journalEntryId = s(entry), t.fromAccountId = s(from), t.toAccountId = s(to), t.amount = amount, t.groupRef = textOrNull(groupRef))
                               .returning(t.id));
        return u(rows.front().id.value());
      });
  }

  void insertPostings(const std::vector<PostingRecord>& postings) override
  {
    if (postings.empty())
      return;
    guarded(
      [&]
      {
        const db::ledger::LedgerPosting p{};
        auto insert = sqlpp::insert_into(p).columns(p.journalEntryId, p.transferId, p.accountId, p.seq, p.amount, p.balanceAfter);
        for (const auto& r : postings)
        {
          insert.values.add(p.journalEntryId = s(r.entryId), p.transferId = s(r.transferId), p.accountId = s(r.accountId), p.seq = s(r.seq), p.amount = r.amount,
                            p.balanceAfter = r.balanceAfter);
        }
        (*conn_)(insert);
      });
  }

  bool updateAccount(AccountId id, Amount balance, Seq newSeq, Seq expectedSeq) override
  {
    return guarded(
      [&]
      {
        const db::ledger::LedgerAccount a{};
        return (*conn_)(sqlpp::update(a).set(a.balance = balance, a.seq = s(newSeq)).where(a.id == s(id) and a.seq == s(expectedSeq))) == 1;
      });
  }

  void closeAccount(AccountId id) override
  {
    guarded(
      [&]
      {
        const db::ledger::LedgerAccount a{};
        (*conn_)(sqlpp::update(a).set(a.status = "closed", a.closedAt = std::chrono::system_clock::now()).where(a.id == s(id) and a.status == "open"));
      });
  }

  std::optional<JournalEntryRecord> loadEntry(JournalEntryId id) override
  {
    return guarded([&] { return loadEntryWith(*conn_, id); });
  }

  std::optional<AccountRecord> loadAccount(AccountId id) override
  {
    return guarded([&] { return accountWhereId(*conn_, id); });
  }

  void commit() override
  {
    if (!owned_)
      throw std::logic_error("a joined transaction is committed by its owner");
    execute(*conn_, "COMMIT");
    done_ = true;
  }

  void rollback() override
  {
    if (!owned_)
      throw std::logic_error("a joined transaction is rolled back by its owner");
    done_ = true;
    execute(*conn_, "ROLLBACK");
  }

private:
  Lease lease_;
  Conn* conn_;
  bool owned_;
  bool done_ = false;
};

} // namespace

void execute(Conn& conn, const std::string& sql)
{
  guarded([&] { conn.execute(sql); });
}

void applyMigrationFile(Conn& conn, const std::string& path)
{
  std::ifstream in(path);
  if (!in)
    throw StorageError("can't open migration " + path);
  std::stringstream text;
  text << in.rdbuf();
  const std::string all  = text.str();
  const auto up          = all.find("-- migrate:up");
  const auto down        = all.find("-- migrate:down");
  const std::size_t from = up == std::string::npos ? 0 : up;
  execute(conn, all.substr(from, down == std::string::npos ? std::string::npos : down - from));
}

PostgresStorage::PostgresStorage(ConnectionSource source) : source_(std::move(source))
{
}

std::unique_ptr<StorageTx> PostgresStorage::begin()
{
  return std::make_unique<PgTx>(source_());
}

std::unique_ptr<StorageTx> PostgresStorage::join(Conn& callerConnection)
{
  return std::make_unique<PgTx>(callerConnection);
}

std::optional<AccountRecord> PostgresStorage::findAccount(const AccountKey& key)
{
  auto lease = source_();
  return guarded(
    [&]() -> std::optional<AccountRecord>
    {
      const db::ledger::LedgerAccount a{};
      auto rows = (*lease.conn)(sqlpp::select(sqlpp::all_of(a)).from(a).where(keyIs(a, key)));
      if (rows.empty())
        return std::nullopt;
      return accountFrom(rows.front());
    });
}

std::optional<AccountRecord> PostgresStorage::account(AccountId id)
{
  auto lease = source_();
  return guarded([&] { return accountWhereId(*lease.conn, id); });
}

std::vector<AccountRecord> PostgresStorage::accountsOfOwner(OwnerId owner, const std::vector<AccountTypeId>& types)
{
  if (types.empty())
    return {};
  auto lease = source_();
  return guarded(
    [&]
    {
      const db::ledger::LedgerAccount a{};
      std::vector<std::int64_t> typeIds;
      for (auto t : types)
        typeIds.push_back(static_cast<std::int64_t>(t));
      std::vector<AccountRecord> out;
      for (const auto& r :
           (*lease.conn)(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.ownerId == s(owner) and a.typeId.in(sqlpp::value_list(typeIds))).order_by(a.id.asc())))
      {
        out.push_back(accountFrom(r));
      }
      return out;
    });
}

std::optional<JournalEntryRecord> PostgresStorage::entry(JournalEntryId id)
{
  auto lease = source_();
  return guarded([&] { return loadEntryWith(*lease.conn, id); });
}

std::vector<JournalEntryId> PostgresStorage::entriesByLink(const Link& link)
{
  auto lease = source_();
  return guarded(
    [&]
    {
      const db::ledger::LedgerJournalEntryLink l{};
      std::vector<JournalEntryId> out;
      for (const auto& r : (*lease.conn)(sqlpp::select(l.journalEntryId)
                                           .from(l)
                                           .where(l.linkKindId == static_cast<std::int64_t>(link.kind) and l.ref == link.ref)
                                           .order_by(l.journalEntryId.asc())))
      {
        out.push_back(u(r.journalEntryId.value()));
      }
      return out;
    });
}

std::optional<JournalEntryId> PostgresStorage::latestEntryOf(const std::vector<AccountId>& accounts, TemplateId templ)
{
  if (accounts.empty())
    return std::nullopt;
  auto lease = source_();
  return guarded(
    [&]() -> std::optional<JournalEntryId>
    {
      const db::ledger::LedgerPosting p{};
      const db::ledger::LedgerJournalEntry je{};
      std::vector<std::int64_t> ids;
      for (auto a : accounts)
        ids.push_back(s(a));
      auto rows = (*lease.conn)(sqlpp::select(sqlpp::max(p.journalEntryId).as(latest))
                                  .from(p.join(je).on(je.id == p.journalEntryId))
                                  .where(p.accountId.in(sqlpp::value_list(ids)) and je.templateId == static_cast<std::int64_t>(templ)));
      if (rows.empty() || rows.front().latest.is_null())
        return std::nullopt;
      return u(rows.front().latest.value());
    });
}

std::vector<TransferRecord> PostgresStorage::transfersOf(AccountId account, std::size_t limit)
{
  auto lease = source_();
  return guarded(
    [&]
    {
      const db::ledger::LedgerTransfer t{};
      std::vector<TransferRecord> out;
      for (const auto& r : (*lease.conn)(sqlpp::select(t.id, t.fromAccountId, t.toAccountId, t.amount, t.groupRef)
                                           .from(t)
                                           .where(t.fromAccountId == s(account) or t.toAccountId == s(account))
                                           .order_by(t.id.asc())
                                           .limit(limit)))
      {
        std::optional<std::string> group;
        if (!r.groupRef.is_null())
          group = r.groupRef.value();
        out.push_back(TransferRecord{ u(r.id.value()), u(r.fromAccountId.value()), u(r.toAccountId.value()), r.amount.value(), group });
      }
      return out;
    });
}

std::vector<AccountRecord> PostgresStorage::accountsAfter(AccountId afterId, std::size_t limit)
{
  auto lease = source_();
  return guarded(
    [&]
    {
      const db::ledger::LedgerAccount a{};
      std::vector<AccountRecord> out;
      for (const auto& r : (*lease.conn)(sqlpp::select(sqlpp::all_of(a)).from(a).where(a.id > s(afterId)).order_by(a.id.asc()).limit(limit)))
        out.push_back(accountFrom(r));
      return out;
    });
}

std::vector<PostingRecord> PostgresStorage::postingsOf(AccountId account, Seq afterSeq)
{
  auto lease = source_();
  return guarded(
    [&]
    {
      const db::ledger::LedgerPosting p{};
      std::vector<PostingRecord> out;
      for (const auto& r : (*lease.conn)(sqlpp::select(p.accountId, p.transferId, p.journalEntryId, p.seq, p.amount, p.balanceAfter)
                                           .from(p)
                                           .where(p.accountId == s(account) and p.seq > s(afterSeq))
                                           .order_by(p.seq.asc())))
      {
        out.push_back(PostingRecord{ u(r.accountId.value()), u(r.transferId.value()), u(r.journalEntryId.value()), u(r.seq.value()), r.amount.value(),
                                     r.balanceAfter.value() });
      }
      return out;
    });
}

std::vector<JournalEntryRecord> PostgresStorage::entriesAfter(JournalEntryId afterId, std::size_t limit)
{
  auto lease = source_();
  return guarded(
    [&]
    {
      const db::ledger::LedgerJournalEntry je{};
      std::vector<JournalEntryRecord> out;
      for (const auto& r : (*lease.conn)(sqlpp::select(sqlpp::all_of(je)).from(je).where(je.id > s(afterId)).order_by(je.id.asc()).limit(limit)))
        out.push_back(entryFrom(r));
      if (out.empty())
        return out;
      std::map<JournalEntryId, JournalEntryRecord*> byId;
      for (auto& e : out)
        byId.emplace(e.id, &e);
      loadDetails(*lease.conn, byId, out.front().id, out.back().id);
      return out;
    });
}

std::vector<StorageReader::UnitSum> PostgresStorage::balanceSumsByUnit()
{
  auto lease = source_();
  return guarded(
    [&]
    {
      const db::ledger::LedgerAccount a{};
      std::vector<UnitSum> out;
      for (const auto& r : (*lease.conn)(sqlpp::select(a.moneyType, a.currency, sqlpp::sum(a.balance).as(total))
                                           .from(a)
                                           .unconditionally()
                                           .group_by(a.moneyType, a.currency)
                                           .order_by(a.moneyType.asc(), a.currency.asc())))
      {
        out.push_back(UnitSum{ Unit{ static_cast<MoneyType>(r.moneyType.value()), static_cast<Currency>(r.currency.value()) }, r.total.value() });
      }
      return out;
    });
}

std::vector<StorageReader::UnitSum> PostgresStorage::balanceSumsOfType(AccountTypeId type)
{
  auto lease = source_();
  return guarded(
    [&]
    {
      const db::ledger::LedgerAccount a{};
      std::vector<UnitSum> out;
      for (const auto& r : (*lease.conn)(sqlpp::select(a.moneyType, a.currency, sqlpp::sum(a.balance).as(total))
                                           .from(a)
                                           .where(a.typeId == static_cast<std::int64_t>(type))
                                           .group_by(a.moneyType, a.currency)
                                           .order_by(a.moneyType.asc(), a.currency.asc())))
      {
        out.push_back(UnitSum{ Unit{ static_cast<MoneyType>(r.moneyType.value()), static_cast<Currency>(r.currency.value()) }, r.total.value() });
      }
      return out;
    });
}

std::optional<StorageReader::Checkpoint> PostgresStorage::checkpoint(AccountId account)
{
  auto lease = source_();
  return guarded(
    [&]() -> std::optional<Checkpoint>
    {
      const db::ledger::LedgerReconciliationCheckpoint chk{};
      auto rows = (*lease.conn)(sqlpp::select(chk.verifiedSeq, chk.verifiedBalance).from(chk).where(chk.accountId == s(account)));
      if (rows.empty())
        return std::nullopt;
      return Checkpoint{ u(rows.front().verifiedSeq.value()), rows.front().verifiedBalance.value() };
    });
}

void PostgresStorage::saveCheckpoint(AccountId account, Checkpoint cp)
{
  auto lease = source_();
  guarded(
    [&]
    {
      const db::ledger::LedgerReconciliationCheckpoint chk{};
      (*lease.conn)(sqlpp::postgresql::insert_into(chk)
                      .set(chk.accountId = s(account), chk.verifiedSeq = s(cp.seq), chk.verifiedBalance = cp.balance)
                      .on_conflict(chk.accountId)
                      .do_update(chk.verifiedSeq = s(cp.seq), chk.verifiedBalance = cp.balance, chk.verifiedAt = std::chrono::system_clock::now()));
    });
}

std::vector<std::string> PostgresStorage::verifyCatalog(const Catalog& catalog)
{
  auto lease = source_();
  auto& c    = *lease.conn;
  std::vector<std::string> diffs;
  auto compare = [&](const std::string& what, const std::map<std::uint64_t, std::string>& expected, const std::map<std::uint64_t, std::string>& actual)
  {
    for (const auto& [id, v] : expected)
    {
      auto it = actual.find(id);
      if (it == actual.end())
        diffs.push_back(what + " " + std::to_string(id) + " missing in DB");
      else if (it->second != v)
        diffs.push_back(what + " " + std::to_string(id) + ": DB has '" + it->second + "', code has '" + v + "'");
    }
    for (const auto& [id, v] : actual)
    {
      if (!expected.count(id))
        diffs.push_back(what + " " + std::to_string(id) + " exists only in DB");
    }
  };
  guarded(
    [&]
    {
      std::map<std::uint64_t, std::string> expected, actual;

      for (const auto& [id, d] : catalog.ownerKinds())
        expected[id] = d.code + "|" + (d.hasOwnerId ? "1" : "0");
      const db::ledger::LedgerOwnerKind ok{};
      for (const auto& r : c(sqlpp::select(ok.id, ok.code, ok.hasOwnerId).from(ok).unconditionally()))
        actual[u(r.id.value())] = r.code.value() + "|" + (r.hasOwnerId.value() ? "1" : "0");
      compare("owner kind", expected, actual);

      expected.clear();
      actual.clear();
      for (const auto& [id, d] : catalog.refKinds())
        expected[id] = d.code;
      const db::ledger::LedgerRefKind rk{};
      for (const auto& r : c(sqlpp::select(rk.id, rk.code).from(rk).unconditionally()))
        actual[u(r.id.value())] = r.code.value();
      compare("ref kind", expected, actual);

      expected.clear();
      actual.clear();
      for (const auto& [id, d] : catalog.linkKinds())
        expected[id] = d.code;
      const db::ledger::LedgerLinkKind lk{};
      for (const auto& r : c(sqlpp::select(lk.id, lk.code).from(lk).unconditionally()))
        actual[u(r.id.value())] = r.code.value();
      compare("link kind", expected, actual);

      expected.clear();
      actual.clear();
      for (const auto& [id, d] : catalog.accountTypes())
      {
        expected[id] = d.code + "|" + std::to_string(d.ownerKind) + "|" + (d.refKind ? std::to_string(*d.refKind) : "NULL") + "|" +
                       (d.allowNegative ? "1" : "0") + "|" + d.notes;
      }
      const db::ledger::LedgerAccountType at{};
      for (const auto& r : c(sqlpp::select(at.id, at.code, at.ownerKindId, at.refKindId, at.allowNegative, at.notes).from(at).unconditionally()))
      {
        actual[u(r.id.value())] = r.code.value() + "|" + std::to_string(r.ownerKindId.value()) + "|" +
                                  (r.refKindId.is_null() ? std::string("NULL") : std::to_string(r.refKindId.value())) + "|" +
                                  (r.allowNegative.value() ? "1" : "0") + "|" + r.notes.value();
      }
      compare("account type", expected, actual);
    });
  return diffs;
}

} // namespace ledger::pg
