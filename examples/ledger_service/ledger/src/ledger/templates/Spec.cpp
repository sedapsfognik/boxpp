#include "ledger/templates/Spec.hpp"

#include "JournalEntryDraftValidator.hpp"
#include "ledger/core/Made.hpp"

#include <utility>

namespace ledger::templates
{

Result<JournalEntrySpec> spec(const JournalEntryDraft::Fields& fields, Planner planner) noexcept
{
  const auto draft = made(JournalEntryDraftValidator::create(fields));
  if (!draft.value)
  {
    return Result<JournalEntrySpec>::fail("journal entry: " + draft.error);
  }
  return Result<JournalEntrySpec>::of(JournalEntrySpec(*draft.value, std::move(planner)));
}

} // namespace ledger::templates
