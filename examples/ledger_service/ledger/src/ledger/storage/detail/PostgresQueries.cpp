#include "ledger/storage/detail/PostgresQueries.hpp"

// Generated at build time from db/ledger/schema.sql: db::ledger::LedgerAccount, …
#include "AccountDataValidator.hpp"
#include "JournalEntryDataValidator.hpp"
#include "JournalEntryHeaderDataValidator.hpp"
#include "JournalEntryLinkValidator.hpp"
#include "PostingDataValidator.hpp"
#include "TransferDataValidator.hpp"
#include "db/ledger.h"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/StableText.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/storage/detail/PostgresColumns.hpp"
#include "ledger/storage/detail/PostgresRows.hpp"

#include <cstdint>
#include <map>

#include <boxpp/CheckedAccess.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

namespace ledger::pg
{

namespace
{

// The condition that finds an account by what identifies it.
auto identifiedBy(const db::ledger::LedgerAccount& table, const Account& account)
{
  return table.typeId == col(account.type_id()) && table.ownerId == big(account.owner_id()) && table.moneyTypeId == col(account.money_type_id()) &&
         table.currencyId == col(account.currency_id()) && table.ref == account.ref().value();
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

} // namespace

StorageResult<std::optional<AccountData>> accountWhereId(sqlpp::postgresql::connection& connection, const AccountId& id)
{
  const db::ledger::LedgerAccount accounts{};
  return firstModel<AccountDataValidator>(connection(sqlpp::select(sqlpp::all_of(accounts)).from(accounts).where(accounts.id == big(id))), "ledger_account");
}

StorageResult<std::optional<AccountData>> accountWhereIdentity(sqlpp::postgresql::connection& connection, const Account& account)
{
  const db::ledger::LedgerAccount accounts{};
  return firstModel<AccountDataValidator>(connection(sqlpp::select(sqlpp::all_of(accounts)).from(accounts).where(identifiedBy(accounts, account))),
                                          "ledger_account");
}

StorageResult<AccountId> accountIdCreatingIt(sqlpp::postgresql::connection& connection, const Account& account)
{
  const db::ledger::LedgerAccount accounts{};
  auto found = connection(sqlpp::select(accounts.id).from(accounts).where(identifiedBy(accounts, account)));
  if (const auto* const row = firstRow(found))
  {
    return idFrom<AccountId>(row->id.value(), "ledger_account");
  }
  auto created = connection(sqlpp::postgresql::insert_into(accounts)
                              .set(accounts.typeId      = col(account.type_id()),
                                   accounts.ownerId     = big(account.owner_id()),
                                   accounts.moneyTypeId = col(account.money_type_id()),
                                   accounts.currencyId  = col(account.currency_id()),
                                   accounts.ref         = account.ref().value(),
                                   accounts.statusId    = col(AccountStatus::Open))
                              .on_conflict()
                              .do_nothing()
                              .returning(accounts.id));
  if (const auto* const row = firstRow(created))
  {
    return idFrom<AccountId>(row->id.value(), "ledger_account");
  }
  auto again            = connection(sqlpp::select(accounts.id).from(accounts).where(identifiedBy(accounts, account)));
  const auto* const row = firstRow(again);
  if (!row)
  {
    return StorageResult<AccountId>::fail(StorageFault::Failed, "ledger account " + stableText(account) + " neither created nor found");
  }
  return idFrom<AccountId>(row->id.value(), "ledger_account");
}

StorageResult<std::vector<JournalEntryData>> withParts(sqlpp::postgresql::connection& connection, const std::vector<JournalEntryHeaderData>& headers)
{
  const auto* const first = boxpp::firstOf(headers);
  const auto* const last  = boxpp::lastOf(headers);
  if (!first || !last)
  {
    return StorageResult<std::vector<JournalEntryData>>::of({});
  }
  const std::int64_t lowestId  = big(first->id());
  const std::int64_t highestId = big(last->id());
  std::map<JournalEntryId, JournalEntryData::Fields> byId;
  for (const auto& header : headers)
  {
    byId.insert_or_assign(header.id(), journalEntryFields(header));
  }

  // JournalEntryLink has no journal_entry_id (a link belongs to the journal entry that holds it):
  // the column groups them.
  const db::ledger::LedgerJournalEntryLink links{};
  if (const auto failed = eachModel<JournalEntryLinkValidator>(connection(sqlpp::select(sqlpp::all_of(links))
                                                                            .from(links)
                                                                            .where(links.journalEntryId >= lowestId && links.journalEntryId <= highestId)
                                                                            .order_by(links.journalEntryId.asc(), links.typeId.asc(), links.ref.asc())),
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
    return StorageResult<std::vector<JournalEntryData>>::fail(*failed);
  }
  const db::ledger::LedgerTransfer transfers{};
  if (const auto failed = eachModel<TransferDataValidator>(connection(sqlpp::select(sqlpp::all_of(transfers))
                                                                        .from(transfers)
                                                                        .where(transfers.journalEntryId >= lowestId && transfers.journalEntryId <= highestId)
                                                                        .order_by(transfers.id.asc())),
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
    return StorageResult<std::vector<JournalEntryData>>::fail(*failed);
  }
  const db::ledger::LedgerPosting postings{};
  if (const auto failed = eachModel<PostingDataValidator>(connection(sqlpp::select(sqlpp::all_of(postings))
                                                                       .from(postings)
                                                                       .where(postings.journalEntryId >= lowestId && postings.journalEntryId <= highestId)
                                                                       .order_by(postings.id.asc())),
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
    return StorageResult<std::vector<JournalEntryData>>::fail(*failed);
  }

  std::vector<JournalEntryData> out;
  for (const auto& [id, fields] : byId)
  {
    const auto journalEntry = asResult(JournalEntryDataValidator::create(fields));
    if (!journalEntry.value)
    {
      return StorageResult<std::vector<JournalEntryData>>::fail(corrupt("ledger_journal_entry", journalEntry.error));
    }
    out.push_back(*journalEntry.value);
  }
  return StorageResult<std::vector<JournalEntryData>>::of(std::move(out));
}

StorageResult<std::optional<JournalEntryData>> journalEntryWhereId(sqlpp::postgresql::connection& connection, const JournalEntryId& id)
{
  const db::ledger::LedgerJournalEntry journalEntries{};
  const auto header = firstModel<JournalEntryHeaderDataValidator>(
    connection(sqlpp::select(sqlpp::all_of(journalEntries)).from(journalEntries).where(journalEntries.id == big(id))), "ledger_journal_entry");
  if (!header.ok())
  {
    return StorageResult<std::optional<JournalEntryData>>::fail(failureOf(header));
  }
  if (!header.value->has_value())
  {
    return StorageResult<std::optional<JournalEntryData>>::of(std::nullopt);
  }
  const auto whole = withParts(connection, {**header.value});
  if (!whole.ok())
  {
    return StorageResult<std::optional<JournalEntryData>>::fail(failureOf(whole));
  }
  const auto* const journalEntry = boxpp::firstOf(*whole.value);
  return journalEntry ? StorageResult<std::optional<JournalEntryData>>::of(*journalEntry) : StorageResult<std::optional<JournalEntryData>>::of(std::nullopt);
}

} // namespace ledger::pg
