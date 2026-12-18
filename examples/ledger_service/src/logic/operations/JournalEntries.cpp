#include "logic/operations/JournalEntries.hpp"

#include "JournalEntryDraftValidator.hpp"
#include "logic/core/AsResult.hpp"

#include <utility>

namespace ledger::operations
{

Result<JournalEntrySpec> getJournalEntrySpec(const JournalEntryDraft::Fields& fields, Planner planner) noexcept
{
  const Result<JournalEntryDraft> draft = asResult(JournalEntryDraftValidator::create(fields));
  if (!draft.value)
  {
    return Result<JournalEntrySpec>::fail("journal entry: " + draft.error);
  }

  return Result<JournalEntrySpec>::of(JournalEntrySpec(*draft.value, std::move(planner)));
}

} // namespace ledger::operations
