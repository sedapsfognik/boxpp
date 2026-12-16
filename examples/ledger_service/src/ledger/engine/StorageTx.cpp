#include "ledger/engine/StorageTx.hpp"

#include "LockedAccountsDataValidator.hpp"
#include "PostedEntryDataValidator.hpp"
#include "ledger/core/ExpectValid.hpp"

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace ledger
{

namespace
{

// What a posting needs of the journal entry posted under its key.
PostedEntryData postedEntryOf(const JournalEntryHeaderData& header) noexcept
{
  return expectValid(PostedEntryDataValidator::create({
                       .id           = header.id(),
                       .request_hash = header.request_hash(),
                     }),
                     "a stored journal entry's id and request hash");
}

} // namespace

boxpp::StorageResult<LockedAccountsData> StorageTx::lockAccountsAndFindPosted(const std::vector<Account>& accounts, const IdempotencyKey& key) noexcept
{
  const boxpp::StorageResult<std::vector<AccountData>> locked = resolveAndLockAccounts(accounts);
  const std::vector<AccountData>* const lockedRows            = valueOf(locked);
  if (!lockedRows)
  {
    return boxpp::StorageResult<LockedAccountsData>::ofError(errorOf(locked));
  }

  const boxpp::StorageResult<std::optional<JournalEntryHeaderData>> found = findByIdempotencyKey(key);
  const std::optional<JournalEntryHeaderData>* const header               = valueOf(found);
  if (!header)
  {
    return boxpp::StorageResult<LockedAccountsData>::ofError(errorOf(found));
  }

  const std::optional<PostedEntryData> postedBefore = *header ? std::optional<PostedEntryData>(postedEntryOf(**header)) : std::nullopt;
  return boxpp::StorageResult<LockedAccountsData>::of(expectValid(LockedAccountsDataValidator::create({
                                                                    .accounts      = *lockedRows,
                                                                    .posted_before = postedBefore,
                                                                  }),
                                                                  "locked accounts and the entry posted before"));
}

} // namespace ledger
