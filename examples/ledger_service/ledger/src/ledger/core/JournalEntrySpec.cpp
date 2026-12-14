#include "ledger/core/JournalEntrySpec.hpp"

#include <utility>

namespace ledger
{

JournalEntrySpec::JournalEntrySpec(JournalEntryDraft draft, Planner planner) noexcept : JournalEntryDraft(std::move(draft)), planner(std::move(planner))
{
}

} // namespace ledger
