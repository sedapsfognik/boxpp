#include "support/P2pSpec.hpp"

#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestValues.hpp"

namespace ledger::test
{

JournalEntrySpec p2pSpec(const std::uint64_t from, const std::uint64_t to, const std::int64_t amount, const std::optional<std::string>& key) noexcept
{
  return must(templates::journalEntrySpec({
    .template_id      = JournalTemplate::P2pTransferred,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::TransferMoneyP2P,
    .idempotency_key  = key ? std::optional<IdempotencyKey>(strong<IdempotencyKey>(*key)) : std::nullopt,
    .transfers        = {templates::transfer(availableAccount(from), availableAccount(to), strong<PositiveCents>(amount))},
  }));
}

} // namespace ledger::test
