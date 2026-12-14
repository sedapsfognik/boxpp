#pragma once

#include "JournalEntryDraft.hpp"
#include "ledger/core/Planner.hpp"

namespace ledger
{

// What a template asks the engine to post: its generated draft, and the planner a model can't hold.
struct JournalEntrySpec : JournalEntryDraft
{
  JournalEntrySpec(JournalEntryDraft draft, Planner planner = nullptr) noexcept;

  Planner planner = nullptr;
};

} // namespace ledger
