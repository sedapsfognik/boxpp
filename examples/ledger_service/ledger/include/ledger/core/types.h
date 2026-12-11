#pragma once

// Core value types of the ledger. Pure data, no I/O. Every kind of value the chart names (account
// types, templates, owner/ref/link types, money types, currencies, reasons, posting results) is an
// enum generated from the service's spec (protocol/spec/enums/*.yaml): the YAML is the definition,
// the code uses the generated enum, and raw numbers become enums only at the storage boundary.

#include "generated/cpp/enums/AccountType.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/JournalTemplate.hpp"
#include "generated/cpp/enums/LinkType.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/enums/OwnerType.hpp"
#include "generated/cpp/enums/PostingResult.hpp"
#include "generated/cpp/enums/RefType.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"

#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <initializer_list>

namespace ledger
{

// The spec's enums, by the names the ledger uses
using AccountType         = ledger_api::AccountType;         // the chart of accounts (player_available, house_rake, ...)
using JournalTemplate     = ledger_api::JournalTemplate;     // the posting rule (deposit_approve, hand_settlement, ...)
using OwnerType           = ledger_api::OwnerType;           // player, house, external, pool
using RefType             = ledger_api::RefType;             // what an account's ref names (game session, bonus, shard, ...)
using LinkType            = ledger_api::LinkType;            // what a journal entry link points at (payment tx, game round, ...)
using MoneyType           = ledger_api::MoneyType;           // real, play, chips, and the ledger's non-cash units (wager, allowance, rake points)
using Currency            = ledger_api::Currency;            // ISO 4217 numeric code, or the ledger's own for chips and coins
using UpdateBalanceReason = ledger_api::UpdateBalanceReason; // the platform's reason: stored, validated per template
using PostingResult       = ledger_api::PostingResult;       // what a posting did

// Money and positions in the journal
using Amount = std::int64_t;  // signed amount in minor units of its unit (cents, chips, WAGER points); never floating point
using Seq    = std::uint64_t; // per-account version: +1 per posting, contiguous from 1 (ledger_account.seq, ledger_posting.seq)

// Row ids (assigned by the storage; never chosen by callers)
using AccountId      = std::uint64_t; // ledger_account.id: one ledger account (resolved from an AccountKey)
using JournalEntryId = std::uint64_t; // ledger_journal_entry.id: one business event
using TransferId     = std::uint64_t; // ledger_transfer.id: one "from -> to : amount" movement inside an entry

// Who owns a ledger account within its owner type: the player id for players, 0 for the others
using OwnerId = std::uint64_t;

// A template's version; a changed rule is a new version, old entries keep theirs
using TemplateVersion = std::uint16_t;

// What an amount is measured in: a money type and a currency, always both (the API's MoneyConfig;
// with an amount, Funds). A journal entry balances to zero per unit. A non-cash unit (wagering
// progress, a bonus allowance, the live-bonus slot, rake points) is just another money type.
struct Unit
{
  MoneyType moneyType{};
  Currency currency{};
  auto operator<=>(const Unit&) const = default;

  // "moneyType/currency", e.g. "1/978".
  std::string toString() const noexcept;
};

// An amount with its unit: what the API calls Funds. Every amount a template takes is one, so no
// amount travels without its money type and currency. `amount` may be signed where a template
// says so (a manual adjustment, a hand's net).
struct Funds
{
  Unit unit;
  Amount amount                        = 0;
  auto operator<=>(const Funds&) const = default;
};

// Whether every Funds is in `unit` (nullopt ones are absent and pass).
inline bool allIn(const Unit& unit, std::initializer_list<std::optional<Funds>> funds) noexcept
{
  for (const auto& f : funds)
  {
    if (f && f->unit != unit)
    {
      return false;
    }
  }
  return true;
}

// Identifies one ledger account. Accounts are created lazily the first time a key is used.
struct AccountKey
{
  AccountType type{};
  OwnerId owner = 0; // id within the type's owner type; 0 when the owner type has no ids
  Unit unit;
  std::string ref; // id of the type's ref type; empty when the type has none
  auto operator<=>(const AccountKey&) const = default;

  // "type=1 owner=5 unit=1/978 ref=t1". Part of some idempotency keys (opening balance, restore):
  // keep the format stable once it is used in production.
  std::string toString() const noexcept;
};

struct TransferSpec
{
  AccountKey from;
  AccountKey to;
  Amount amount                       = 0;            // > 0; postings are derived: from −amount, to +amount
  std::optional<std::string> groupRef = std::nullopt; // template-defined sub-group (poker: pot index)
};

// A reference from a journal entry to something outside the ledger.
struct Link
{
  LinkType type{};
  std::string ref;
  auto operator<=>(const Link&) const = default;
};

struct TemplateRef
{
  JournalTemplate id{};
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
  // Balance of a locked account. A key the spec didn't declare (transfers, reads or closeAfter)
  // isn't locked: it reads 0 and the engine refuses the entry as Invalid.
  virtual Amount balance(const AccountKey& key) const noexcept = 0;
  virtual bool isOpen(const AccountKey& key) const noexcept    = 0;
};

// What a planner adds to the journal entry, decided on locked balances.
struct Plan
{
  std::vector<TransferSpec> transfers = {};           // zero-amount transfers are dropped
  std::vector<AccountKey> closeAfter  = {};           // closed after posting; must end at balance 0
  std::optional<std::string> reject   = std::nullopt; // set → PreconditionFailed with this message

  static Plan rejected(std::string why) noexcept;
};

using Planner = std::function<Plan(const BalanceView&)>;

struct JournalEntrySpec
{
  // templ, reason and service: a template's spec() fills them; validateSpec refuses an entry without them.
  TemplateRef templ{};
  UpdateBalanceReason reason{};
  std::string service                       = {}; // posting service, checked against the template's allow-list
  std::optional<std::string> idempotencyKey = std::nullopt;
  std::vector<Link> links                   = {};
  std::optional<std::string> metadataJson   = std::nullopt;
  std::optional<std::string> actor          = std::nullopt;
  std::optional<std::string> comment        = std::nullopt;

  std::vector<TransferSpec> transfers = {};      // fixed transfers
  std::vector<AccountKey> reads       = {};      // extra accounts the planner reads (locked, not moved)
  Planner planner                     = nullptr; // optional: more transfers decided under the lock
  std::string plannerInput            = {};      // the planner's parameters, part of the request hash
  std::vector<AccountKey> closeAfter  = {};      // accounts to close after posting (must end at 0)
  // Entries this one acts on (a rollback's targets). Checked under the locks: refused when one of
  // them was reversed, or another entry of the same template already acted on it; and an entry
  // acted on can no longer be reversed. Each becomes a JournalEntry link.
  std::vector<JournalEntryId> actsOn = {};
};

struct PostedTransfer
{
  TransferId id = 0;
  AccountKey from;
  AccountKey to;
  AccountId fromId                    = 0;
  AccountId toId                      = 0;
  Amount amount                       = 0;
  std::optional<std::string> groupRef = std::nullopt;
};

struct PostOutcome
{
  PostingResult result   = PostingResult::Invalid;
  JournalEntryId entryId = 0; // set for Posted and AlreadyPosted
  std::string message;
  std::vector<PostedTransfer> transfers = {}; // Posted only
  std::map<AccountKey, Amount> balances = {}; // balances after the entry, Posted only
  std::vector<AccountKey> closed        = {}; // NothingToPost only: empty accounts the call closed

  bool ok() const noexcept;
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
  TransferId id                       = 0;
  AccountId fromId                    = 0;
  AccountId toId                      = 0;
  Amount amount                       = 0;
  std::optional<std::string> groupRef = std::nullopt;
};

struct JournalEntryRecord
{
  JournalEntryId id = 0;
  TemplateRef templ;
  UpdateBalanceReason reason{};
  std::string service;
  std::optional<std::string> idempotencyKey = std::nullopt;
  std::string requestHash;
  std::optional<std::string> metadataJson = std::nullopt;
  std::optional<JournalEntryId> reverses  = std::nullopt;
  std::optional<std::string> actor        = std::nullopt;
  std::optional<std::string> comment      = std::nullopt;
  std::vector<Link> links                 = {};
  std::vector<TransferRecord> transfers   = {};
  std::vector<PostingRecord> postings     = {};
};

} // namespace ledger
