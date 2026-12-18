#include "support/P2pSpec.hpp"

#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestValues.hpp"

namespace ledger::test
{

JournalEntrySpec p2pSpec(const std::uint64_t from, const std::uint64_t to, const std::int64_t amount, const std::optional<std::string>& key) noexcept
{
  return must(operations::getJournalEntrySpec({
    .operation_id      = LedgerOperation::P2pTransferred,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::TransferMoneyP2P,
    .idempotency_key   = key ? std::optional<IdempotencyKey>(strong<IdempotencyKey>(*key)) : std::nullopt,
    .transfers         = {operations::transfer(availableAccount(from), availableAccount(to), strong<PositiveCents>(amount))},
  }));
}

} // namespace ledger::test
