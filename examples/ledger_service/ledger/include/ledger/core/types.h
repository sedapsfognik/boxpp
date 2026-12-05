#pragma once

// Core value types of the ledger. Pure data, no I/O. The engine knows nothing about games,
// payments or providers: every id below is a plain number whose meaning is defined by the
// catalog (core/catalog.h) that the template modules register.

#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

// Money and positions in the journal
using Amount = std::int64_t;  // signed amount in minor units of its unit (cents, chips, WAGER points); never floating point
using Seq    = std::uint64_t; // per-account version: +1 per posting, contiguous from 1 (ledger_account.seq, ledger_posting.seq)

// Row ids (AUTO_INCREMENT in MySQL, assigned by the storage; never chosen by callers)
using AccountId      = std::uint64_t; // ledger_account.id: one ledger account (resolved from an AccountKey)
using JournalEntryId = std::uint64_t; // ledger_journal_entry.id: one business event
using TransferId     = std::uint64_t; // ledger_transfer.id: one "from -> to : amount" movement inside an entry

// Who owns a ledger account
using OwnerId     = std::uint64_t; // id within the owner kind (player id for players); 0 when the kind has no ids
using OwnerKindId = std::uint16_t; // ledger_owner_kind.id: player, house, external, pool, ...

// Catalog ids: stable numbers defined by the template modules (chart.h) and seeded into the DB
using AccountTypeId   = std::uint16_t; // ledger_account_type.id: the chart of accounts (player_available, house_rake, ...)
using RefKindId       = std::uint16_t; // ledger_ref_kind.id: what an account's ref names (game session, bonus, shard, ...)
using LinkKindId      = std::uint16_t; // ledger_link_kind.id: what a journal entry link points at (payment tx, game round, ...)
using TemplateId      = std::uint16_t; // journal entry template (deposit_approve, hand_settlement, ...)
using TemplateVersion = std::uint16_t; // template version; a changed rule is a new version, old entries keep theirs

// Business meaning, stored but not interpreted by the engine
using ReasonCode = std::uint32_t; // the platform's reason (today an UpdateBalanceReason value); validated per template

// The two halves of a Unit
using MoneyType = std::uint32_t; // real, play, WAGER, ... (the platform's money types)
using Currency  = std::uint32_t; // ISO 4217 numeric code; 0 when the money type has none

// What an amount is measured in. A journal entry balances to zero per unit. A non-cash unit
// (e.g. wagering progress) is just another money_type value.
struct Unit
{
  MoneyType moneyType                 = 0;
  Currency currency                   = 0;
  auto operator<=>(const Unit&) const = default;

  // "moneyType/currency", e.g. "1/978".
  std::string toString() const;
};

// Identifies one ledger account. Accounts are created lazily the first time a key is used.
struct AccountKey
{
  AccountTypeId type = 0;
  OwnerId owner      = 0; // id within the type's owner kind; 0 when the owner kind has no ids
  Unit unit;
  std::string ref; // id of the type's ref kind; empty when the type has none
  auto operator<=>(const AccountKey&) const = default;

  // "type=1 owner=5 unit=1/978 ref=t1". Part of some idempotency keys (opening balance, restore):
  // keep the format stable once it is used in production.
  std::string toString() const;
};

struct TransferSpec
{
  AccountKey from;
  AccountKey to;
  Amount amount = 0;                   // > 0; postings are derived: from −amount, to +amount
  std::optional<std::string> groupRef; // template-defined sub-group (poker: pot index)
};

// A reference from a journal entry to something outside the ledger.
struct Link
{
  LinkKindId kind = 0;
  std::string ref;
  auto operator<=>(const Link&) const = default;
};

struct TemplateRef
{
  TemplateId id                              = 0;
  TemplateVersion version                    = 0;
  auto operator<=>(const TemplateRef&) const = default;
};

struct AccountState
{
  AccountId id   = 0;
  Amount balance = 0;
  Seq seq        = 0;
  bool open      = true;
  bool exists    = false; // false when the account was created by this very entry
};

// Read access to the locked accounts while a planner runs.
class BalanceView
{
public:
  virtual ~BalanceView() = default;
  // Balance of a locked account. Throws std::logic_error if the key was not declared in the
  // spec (transfers, reads or closeAfter), because then it isn't locked.
  virtual Amount balance(const AccountKey& key) const = 0;
  virtual bool isOpen(const AccountKey& key) const    = 0;
};

// What a planner adds to the journal entry, decided on locked balances.
struct Plan
{
  std::vector<TransferSpec> transfers; // zero-amount transfers are dropped
  std::vector<AccountKey> closeAfter;  // closed after posting; must end at balance 0
  std::optional<std::string> reject;   // set → PreconditionFailed with this message

  static Plan rejected(std::string why);
};

using Planner = std::function<Plan(const BalanceView&)>;

struct JournalEntrySpec
{
  TemplateRef templ;
  ReasonCode reason = 0;
  std::string service; // posting service, checked against the template's allow-list
  std::optional<std::string> idempotencyKey;
  std::vector<Link> links;
  std::optional<std::string> metadataJson;
  std::optional<std::string> actor;
  std::optional<std::string> comment;

  std::vector<TransferSpec> transfers; // fixed transfers
  std::vector<AccountKey> reads;       // extra accounts the planner reads (locked, not moved)
  Planner planner;                     // optional: more transfers decided under the lock
  std::string plannerInput;            // the planner's parameters, part of the request hash
  std::vector<AccountKey> closeAfter;  // accounts to close after posting (must end at 0)
};

enum class PostResult
{
  Posted,
  AlreadyPosted,
  InsufficientFunds,
  AccountClosed,
  PreconditionFailed,
  IdempotencyConflict,
  Invalid,
  Unavailable,   // the database failed, or stayed busy through every retry: nothing was posted
  NothingToPost, // the planner decided, on the locked balances, that nothing moves: no entry (not an error)
};

const char* toString(PostResult r);

struct PostedTransfer
{
  TransferId id = 0;
  AccountKey from;
  AccountKey to;
  AccountId fromId = 0;
  AccountId toId   = 0;
  Amount amount    = 0;
  std::optional<std::string> groupRef;
};

struct PostOutcome
{
  PostResult result      = PostResult::Invalid;
  JournalEntryId entryId = 0; // set for Posted and AlreadyPosted
  std::string message;
  std::vector<PostedTransfer> transfers; // Posted only
  std::map<AccountKey, Amount> balances; // balances after the entry, Posted only
  std::vector<AccountKey> closed;        // NothingToPost only: empty accounts the call closed

  bool ok() const;
};

// --- Records read back from storage -----------------------------------------------------------

struct AccountRecord
{
  AccountId id = 0;
  AccountKey key;
  Amount balance = 0;
  Seq seq        = 0;
  bool open      = true;
};

struct PostingRecord
{
  AccountId accountId    = 0;
  TransferId transferId  = 0;
  JournalEntryId entryId = 0;
  Seq seq                = 0;
  Amount amount          = 0;
  Amount balanceAfter    = 0;
};

struct TransferRecord
{
  TransferId id    = 0;
  AccountId fromId = 0;
  AccountId toId   = 0;
  Amount amount    = 0;
  std::optional<std::string> groupRef;
};

struct JournalEntryRecord
{
  JournalEntryId id = 0;
  TemplateRef templ;
  ReasonCode reason = 0;
  std::string service;
  std::optional<std::string> idempotencyKey;
  std::string requestHash;
  std::optional<std::string> metadataJson;
  std::optional<JournalEntryId> reverses;
  std::optional<std::string> actor;
  std::optional<std::string> comment;
  std::vector<Link> links;
  std::vector<TransferRecord> transfers;
  std::vector<PostingRecord> postings;
};

} // namespace ledger
