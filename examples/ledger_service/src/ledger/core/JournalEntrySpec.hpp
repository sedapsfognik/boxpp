#pragma once

#include "JournalEntryDraft.hpp"
#include "Plan.hpp"
#include "ledger/core/BalanceView.hpp"

#include <functional>

namespace ledger
{

// More transfers decided under the locks, on the balances there.
using Planner = std::function<Plan(const BalanceView&)>;

// What an operation asks the engine to post: its generated draft, and the planner a model can't hold.
struct JournalEntrySpec : JournalEntryDraft
{
  JournalEntrySpec(JournalEntryDraft draft, Planner planner = nullptr) noexcept;

  Planner planner = nullptr;
};

} // namespace ledger
