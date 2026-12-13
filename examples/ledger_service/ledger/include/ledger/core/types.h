#pragma once

// The ledger's vocabulary. Every value the engine, the templates and the storages pass around is a
// generated model or strong type of the protocol (protocol/spec): requests and events in,
// `…Data` from the storage, core models in between (Account, TransferLine, JournalEntryDraft, Plan,
// PostingOutcome, …), responses out. Nothing here re-declares one of them. What stays hand-written
// is what a model can't be: an interface (BalanceView), a callback (Planner) and the one class that
// carries a callback next to its generated data (JournalEntrySpec).

#include "Account.hpp"
#include "AccountData.hpp"
#include "Funds.hpp"
#include "JournalEntryDraft.hpp"
#include "JournalEntryLink.hpp"
#include "JournalTemplateRef.hpp"
#include "MoneyConfig.hpp"
#include "Plan.hpp"
#include "PostingOutcome.hpp"
#include "SignedFunds.hpp"
#include "TransferLine.hpp"
#include "generated/cpp/enums/AccountStatus.hpp"
#include "generated/cpp/enums/AccountType.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/JournalTemplate.hpp"
#include "generated/cpp/enums/LinkType.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/enums/OwnerType.hpp"
#include "generated/cpp/enums/PostingResult.hpp"
#include "generated/cpp/enums/RefType.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/types/AccountId.hpp"
#include "generated/cpp/types/Cents.hpp"
#include "generated/cpp/types/IdempotencyKey.hpp"
#include "generated/cpp/types/JournalEntryId.hpp"
#include "generated/cpp/types/NonZeroCents.hpp"
#include "generated/cpp/types/OwnerId.hpp"
#include "generated/cpp/types/PositiveCents.hpp"
#include "generated/cpp/types/Seq.hpp"
#include "generated/cpp/types/TemplateVersion.hpp"
#include "generated/cpp/types/TransferId.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ledger
{

// The spec's enums and strong types, by the names the ledger uses.
using ledger_api::AccountStatus;       // whether an account takes postings (open, closed)
using ledger_api::AccountType;         // the chart of accounts (player_available, house_rake, ...)
using ledger_api::Currency;            // ISO 4217 numeric code, or the ledger's own for chips and coins
using ledger_api::JournalTemplate;     // the posting rule (deposit_approved, hand_settled, ...)
using ledger_api::LinkType;            // what a journal entry link points at (payment tx, game round, ...)
using ledger_api::MoneyType;           // real, play, chips, and the ledger's non-cash money types
using ledger_api::OwnerType;           // player, house, external, pool
using ledger_api::PostingResult;       // what a posting did
using ledger_api::RefType;             // what an account's ref names (game session, bonus, shard, ...)
using ledger_api::UpdateBalanceReason; // the platform's reason: stored, validated per template

using ledger_api::AccountId;
using ledger_api::Cents;
using ledger_api::IdempotencyKey;
using ledger_api::JournalEntryId;
using ledger_api::NonZeroCents;
using ledger_api::OwnerId;
using ledger_api::PositiveCents;
using ledger_api::Seq;
using ledger_api::TemplateVersion;
using ledger_api::TransferId;

// What arithmetic on money gives: strong numbers compute in their root primitive
// (<boxpp/types/strong_number.hpp>), and a result is typed again with Cents::create and friends.
// Never a floating-point number.
using Amount = std::int64_t;

// Stable text forms, part of some idempotency keys (opening balance, restore): keep them once used
// in production. "1/978"; "type=1 owner=5 unit=1/978 ref=t1" ("unit=" is the money config: the
// old word stays, it is in stored keys).
std::string toText(const MoneyConfig& moneyConfig) noexcept;
std::string toText(const Account& account) noexcept;

// Read access to the locked accounts while a planner runs. An account the draft didn't declare
// (transfers, reads or close_after) isn't locked: it reads 0 / Closed and the engine refuses the
// journal entry as Invalid.
class BalanceView
{
public:
  virtual ~BalanceView()                                              = default;
  virtual Amount balance(const Account& account) const noexcept       = 0;
  virtual AccountStatus status(const Account& account) const noexcept = 0;
};

// More transfers decided under the locks, on the balances there.
using Planner = std::function<Plan(const BalanceView&)>;

// A Plan that refuses the journal entry (PreconditionFailed) with these words, or one that adds
// these transfers (zero amounts aren't transfers: a planner leaves them out) and closes accounts.
Plan rejected(const std::string& why) noexcept;
Plan planned(std::vector<TransferLine> transfers, std::vector<Account> closeAfter = {}) noexcept;

// What a template asks the engine to post: its generated draft, and the planner a model can't hold.
struct JournalEntrySpec : JournalEntryDraft
{
  Planner planner = nullptr;

  JournalEntrySpec(JournalEntryDraft draft, Planner plan = nullptr) noexcept : JournalEntryDraft(std::move(draft)), planner(std::move(plan))
  {
  }
};

// Whether the posting went through (Posted, AlreadyPosted, NothingToPost).
bool posted(const PostingOutcome& outcome) noexcept;

} // namespace ledger
