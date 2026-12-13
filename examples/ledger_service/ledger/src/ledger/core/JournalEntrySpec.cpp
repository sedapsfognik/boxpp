#include "ledger/core/JournalEntrySpec.hpp"

#include <utility>

namespace ledger
{

JournalEntrySpec::JournalEntrySpec(JournalEntryDraft draft, Planner plan) noexcept : JournalEntryDraft(std::move(draft)), planner(std::move(plan))
{
}

} // namespace ledger
