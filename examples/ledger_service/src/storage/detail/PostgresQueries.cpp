#include "storage/detail/PostgresQueries.hpp"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "AccountDataValidator.hpp"
#include "JournalEntryDataValidator.hpp"
#include "JournalEntryHeaderDataValidator.hpp"
#include "JournalEntryLinkValidator.hpp"
#include "PostingDataValidator.hpp"
#include "TransferDataValidator.hpp"
#include "db/ledger.h"
#include "logic/core/AsResult.hpp"
#include "storage/detail/PostgresRows.hpp"

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/PostgresColumns.hpp>
#include <boxpp/service/storage/postgres/PostgresRows.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

// `auto` in this file names only a sqlpp11 type (a statement, a query's result, one of its rows), whose
// name is the library's own operation.

namespace ledger::pg
{

namespace
{

// The condition that finds an account by what identifies it.
auto identifiedBy(const db::ledger::LedgerAccount& table, const Account& account)
{
  return table.typeId == boxpp::enumColumn(account.type_id()) && table.ownerId == boxpp::bigintOf(account.owner_id()) &&
         table.moneyTypeId == boxpp::enumColumn(account.money_type_id()) && table.currencyId == boxpp::enumColumn(account.currency_id()) &&
         table.ref == account.ref().value();
}

// A journal entry as stored, before its links, transfers and postings are added.
JournalEntryData::Fields getJournalEntryFields(const JournalEntryHeaderData& header) noexcept
{
  return JournalEntryData::Fields{
    .operation_id              = header.operation_id(),
    .operation_version         = header.operation_version(),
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

// The links of the journal entries with ids from lowestId to highestId, added to their fields.
// JournalEntryLink has no journal_entry_id (a link belongs to the journal entry that holds it): the
// column groups them.
boxpp::StorageResult<void> addLinks(sqlpp::postgresql::connection& connection,
                                    const std::int64_t lowestId,
                                    const std::int64_t highestId,
                                    std::map<JournalEntryId, JournalEntryData::Fields>& fieldsById)
{
  const db::ledger::LedgerJournalEntryLink links{};
  return boxpp::eachModel<JournalEntryLinkValidator>(connection(sqlpp::select(sqlpp::all_of(links))
                                                                  .from(links)
                                                                  .where(links.journalEntryId >= lowestId && links.journalEntryId <= highestId)
                                                                  .order_by(links.journalEntryId.asc(), links.typeId.asc(), links.ref.asc())),
                                                     "ledger_journal_entry_link",
                                                     [&fieldsById](const auto& row, const JournalEntryLink& link) -> boxpp::StorageResult<void>
                                                     {
                                                       const boxpp::StorageResult<JournalEntryId> owner =
                                                         boxpp::idFrom<JournalEntryId>(row.journalEntryId.value(), "ledger_journal_entry_link");

                                                       if (!owner.ok())
                                                       {
                                                         return boxpp::StorageResult<void>::ofError(errorOf(owner));
                                                       }

                                                       if (JournalEntryData::Fields* const fields = boxpp::valueAt(fieldsById, *owner.value))
                                                       {
                                                         fields->links.push_back(link);
                                                       }

                                                       return boxpp::StorageResult<void>::of();
                                                     });
}

// The transfers of the journal entries with ids from lowestId to highestId, added to their fields.
boxpp::StorageResult<void> addTransfers(sqlpp::postgresql::connection& connection,
                                        const std::int64_t lowestId,
                                        const std::int64_t highestId,
                                        std::map<JournalEntryId, JournalEntryData::Fields>& fieldsById)
{
  const db::ledger::LedgerTransfer transfers{};
  return boxpp::eachModel<TransferDataValidator>(connection(sqlpp::select(sqlpp::all_of(transfers))
                                                              .from(transfers)
                                                              .where(transfers.journalEntryId >= lowestId && transfers.journalEntryId <= highestId)
                                                              .order_by(transfers.id.asc())),
                                                 "ledger_transfer",
                                                 [&fieldsById](const auto&, const TransferData& transfer) noexcept -> boxpp::StorageResult<void>
                                                 {
                                                   if (JournalEntryData::Fields* const fields = boxpp::valueAt(fieldsById, transfer.journal_entry_id()))
                                                   {
                                                     fields->transfers.push_back(transfer);
                                                   }

                                                   return boxpp::StorageResult<void>::of();
                                                 });
}

// The postings of the journal entries with ids from lowestId to highestId, added to their fields.
boxpp::StorageResult<void> addPostings(sqlpp::postgresql::connection& connection,
                                       const std::int64_t lowestId,
                                       const std::int64_t highestId,
                                       std::map<JournalEntryId, JournalEntryData::Fields>& fieldsById)
{
  const db::ledger::LedgerPosting postings{};
  return boxpp::eachModel<PostingDataValidator>(connection(sqlpp::select(sqlpp::all_of(postings))
                                                             .from(postings)
                                                             .where(postings.journalEntryId >= lowestId && postings.journalEntryId <= highestId)
                                                             .order_by(postings.id.asc())),
                                                "ledger_posting",
                                                [&fieldsById](const auto&, const PostingData& posting) noexcept -> boxpp::StorageResult<void>
                                                {
                                                  if (JournalEntryData::Fields* const fields = boxpp::valueAt(fieldsById, posting.journal_entry_id()))
                                                  {
                                                    fields->postings.push_back(posting);
                                                  }

                                                  return boxpp::StorageResult<void>::of();
                                                });
}

// Each journal entry built from its fields, in id order; one its model refuses is Corrupt.
boxpp::StorageResult<std::vector<JournalEntryData>> getJournalEntriesFrom(const std::map<JournalEntryId, JournalEntryData::Fields>& fieldsById) noexcept
{
  std::vector<JournalEntryData> journalEntries;
  for (const auto& [id, fields] : fieldsById)
  {
    const Result<JournalEntryData> journalEntry = asResult(JournalEntryDataValidator::create(fields));
    if (!journalEntry.value)
    {
      return boxpp::StorageResult<std::vector<JournalEntryData>>::ofError(boxpp::corrupt("ledger_journal_entry", journalEntry.error));
    }

    journalEntries.push_back(*journalEntry.value);
  }

  return boxpp::StorageResult<std::vector<JournalEntryData>>::of(std::move(journalEntries));
}

} // namespace

boxpp::StorageResult<std::optional<AccountData>> accountWhereId(sqlpp::postgresql::connection& connection, const AccountId& id)
{
  const db::ledger::LedgerAccount accounts{};
  return boxpp::firstModel<AccountDataValidator>(connection(sqlpp::select(sqlpp::all_of(accounts)).from(accounts).where(accounts.id == boxpp::bigintOf(id))),
                                                 "ledger_account");
}

boxpp::StorageResult<std::optional<AccountData>> accountWhereIdentity(sqlpp::postgresql::connection& connection, const Account& account)
{
  const db::ledger::LedgerAccount accounts{};
  return boxpp::firstModel<AccountDataValidator>(connection(sqlpp::select(sqlpp::all_of(accounts)).from(accounts).where(identifiedBy(accounts, account))),
                                                 "ledger_account");
}

boxpp::StorageResult<AccountId> accountIdCreatingIt(sqlpp::postgresql::connection& connection, const Account& account)
{
  const db::ledger::LedgerAccount accounts{};
  auto found = connection(sqlpp::select(accounts.id).from(accounts).where(identifiedBy(accounts, account)));
  if (const auto* const row = boxpp::firstRow(found))
  {
    return boxpp::idFrom<AccountId>(row->id.value(), "ledger_account");
  }

  auto created = connection(sqlpp::postgresql::insert_into(accounts)
                              .set(accounts.typeId      = boxpp::enumColumn(account.type_id()),
                                   accounts.ownerId     = boxpp::bigintOf(account.owner_id()),
                                   accounts.moneyTypeId = boxpp::enumColumn(account.money_type_id()),
                                   accounts.currencyId  = boxpp::enumColumn(account.currency_id()),
                                   accounts.ref         = account.ref().value(),
                                   accounts.statusId    = boxpp::enumColumn(AccountStatus::Open))
                              .on_conflict()
                              .do_nothing()
                              .returning(accounts.id));

  if (const auto* const row = boxpp::firstRow(created))
  {
    return boxpp::idFrom<AccountId>(row->id.value(), "ledger_account");
  }

  auto again            = connection(sqlpp::select(accounts.id).from(accounts).where(identifiedBy(accounts, account)));
  const auto* const row = boxpp::firstRow(again);
  if (!row)
  {
    return boxpp::StorageResult<AccountId>::ofError(boxpp::StorageErrorType::Unavailable, "ledger account " + account.toJson() + " neither created nor found");
  }

  return boxpp::idFrom<AccountId>(row->id.value(), "ledger_account");
}

boxpp::StorageResult<std::vector<JournalEntryData>> withParts(sqlpp::postgresql::connection& connection, const std::vector<JournalEntryHeaderData>& headers)
{
  const JournalEntryHeaderData* const first = boxpp::firstOf(headers);
  const JournalEntryHeaderData* const last  = boxpp::lastOf(headers);
  if (!first || !last)
  {
    return boxpp::StorageResult<std::vector<JournalEntryData>>::of({});
  }

  const std::int64_t lowestId  = boxpp::bigintOf(first->id());
  const std::int64_t highestId = boxpp::bigintOf(last->id());
  std::map<JournalEntryId, JournalEntryData::Fields> fieldsById;
  for (const JournalEntryHeaderData& header : headers)
  {
    fieldsById.insert_or_assign(header.id(), getJournalEntryFields(header));
  }

  if (const boxpp::StorageResult<void> failed = addLinks(connection, lowestId, highestId, fieldsById); !failed.ok())
  {
    return boxpp::StorageResult<std::vector<JournalEntryData>>::ofError(errorOf(failed));
  }

  if (const boxpp::StorageResult<void> failed = addTransfers(connection, lowestId, highestId, fieldsById); !failed.ok())
  {
    return boxpp::StorageResult<std::vector<JournalEntryData>>::ofError(errorOf(failed));
  }

  if (const boxpp::StorageResult<void> failed = addPostings(connection, lowestId, highestId, fieldsById); !failed.ok())
  {
    return boxpp::StorageResult<std::vector<JournalEntryData>>::ofError(errorOf(failed));
  }

  return getJournalEntriesFrom(fieldsById);
}

boxpp::StorageResult<std::optional<JournalEntryData>> journalEntryWhereId(sqlpp::postgresql::connection& connection, const JournalEntryId& id)
{
  const db::ledger::LedgerJournalEntry journalEntries{};

  const boxpp::StorageResult<std::optional<JournalEntryHeaderData>> header = boxpp::firstModel<JournalEntryHeaderDataValidator>(
    connection(sqlpp::select(sqlpp::all_of(journalEntries)).from(journalEntries).where(journalEntries.id == boxpp::bigintOf(id))), "ledger_journal_entry");

  if (!header.ok())
  {
    return boxpp::StorageResult<std::optional<JournalEntryData>>::ofError(errorOf(header));
  }

  if (!header.value->has_value())
  {
    return boxpp::StorageResult<std::optional<JournalEntryData>>::of(std::nullopt);
  }

  const boxpp::StorageResult<std::vector<JournalEntryData>> whole = withParts(connection, {**header.value});
  if (!whole.ok())
  {
    return boxpp::StorageResult<std::optional<JournalEntryData>>::ofError(errorOf(whole));
  }

  const JournalEntryData* const journalEntry = boxpp::firstOf(*whole.value);
  return journalEntry ? boxpp::StorageResult<std::optional<JournalEntryData>>::of(*journalEntry)
                      : boxpp::StorageResult<std::optional<JournalEntryData>>::of(std::nullopt);
}

} // namespace ledger::pg
