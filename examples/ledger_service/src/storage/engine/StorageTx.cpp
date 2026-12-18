#include "storage/engine/StorageTx.hpp"

#include "LockedAccountsDataValidator.hpp"
#include "PostedEntryDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace ledger
{

namespace
{

// What a posting needs of the journal entry posted under its key.
PostedEntryData getPostedEntry(const JournalEntryHeaderData& header) noexcept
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

  const boxpp::StorageResult<std::optional<JournalEntryHeaderData>> byIdempotencyKey = getByIdempotencyKey(key);
  const std::optional<JournalEntryHeaderData>* const header                          = valueOf(byIdempotencyKey);
  if (!header)
  {
    return boxpp::StorageResult<LockedAccountsData>::ofError(errorOf(byIdempotencyKey));
  }

  const std::optional<PostedEntryData> postedBefore = *header ? std::optional<PostedEntryData>(getPostedEntry(**header)) : std::nullopt;
  return boxpp::StorageResult<LockedAccountsData>::of(expectValid(LockedAccountsDataValidator::create({
                                                                    .accounts      = *lockedRows,
                                                                    .posted_before = postedBefore,
                                                                  }),
                                                                  "locked accounts and the entry posted before"));
}

} // namespace ledger
