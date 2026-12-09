#pragma once

// The ledger inside the service: the engine (ledger/), built in onInit() over boxpp's pool for the
// `ledger` PostgreSQL database, and what every handler shares — units, providers and accounts as
// the protocol's enums, and the one place a posting's outcome becomes an HTTP or RabbitMQ answer.

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/enums/PaymentProvider.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/models/AccountBalanceValidator.hpp"
#include "generated/cpp/models/AccountValidator.hpp"
#include "generated/cpp/models/Funds.hpp"
#include "generated/cpp/models/FundsChange.hpp"
#include "generated/cpp/models/FundsOrZero.hpp"
#include "generated/cpp/models/JournalEntryValidator.hpp"
#include "generated/cpp/models/MoneyConfigValidator.hpp"
#include "generated/cpp/models/PlayerBalancesValidator.hpp"
#include "generated/cpp/models/ReceiptValidator.hpp"
#include "generated/cpp/models/SignedFunds.hpp"
#include "generated/cpp/models/WithdrawalRevisionValidator.hpp"
#include "generated/cpp/models/rmq/EntryPostedValidator.hpp"
#include "generated/cpp/service/LedgerService/LedgerService.hpp"
#include "generated/cpp/types/Actor.hpp"
#include "generated/cpp/types/Cents.hpp"
#include "generated/cpp/types/Comment.hpp"
#include "generated/cpp/types/EntryId.hpp"
#include "generated/cpp/types/IdempotencyKey.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "ledger/engine/ledger.h"
#include "ledger/templates/casino.h"
#include "ledger/templates/common.h"

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/service/ChronResult.hpp>
#include <boxpp/service/RmqResult.hpp>

#include <initializer_list>

namespace ledger_service
{

// The name every journal entry carries as its `service`.
inline constexpr const char* kServiceName = "ledger_service";

// onInit(): the engine over the `ledger` database. Refuses (false) when the chart has errors or the
// database's catalog tables differ from it — a posting would otherwise use ids the database
// disagrees on.
bool start(LedgerService& service);
// onShutdown().
void stop();

// The engine. Before start() (or after stop()) it is a ledger without storage: every posting is
// Invalid and every read Failed, so nothing here throws.
ledger::Ledger& engine();

// The ledger's unit of a MoneyConfig or of any Funds: its money type and currency, always both.
template<class M>
ledger::Unit unitOf(const M& m)
{
  return ledger::Unit{
    .moneyType = m.money_type(),
    .currency  = m.currency(),
  };
}

// The cents of any Funds.
template<class F>
ledger::Amount centsOf(const F& f)
{
  return f.amount().value();
}

// Any API Funds as the ledger's.
template<class F>
ledger::Funds fundsOf(const F& f)
{
  return ledger::Funds{
    .unit   = unitOf(f),
    .amount = centsOf(f),
  };
}

// An optional API Funds (a null pointer) as the ledger's.
template<class F>
std::optional<ledger::Funds> fundsOf(const std::shared_ptr<const F>& f)
{
  return f ? std::optional<ledger::Funds>(fundsOf(*f)) : std::nullopt;
}

// An optional id or text of the API (RefId, uuid, Actor, Comment) as the templates' string.
template<class T>
std::optional<std::string> textOf(const std::optional<T>& v)
{
  return v ? std::optional<std::string>(v->value()) : std::nullopt;
}

// A stored optional value as the API's strong type T. The outer nullopt: the store holds what T
// refuses, which only a corrupt row could.
template<class T, class V>
std::optional<std::optional<T>> optionalAs(const std::optional<V>& v)
{
  if (!v)
  {
    return std::optional<std::optional<T>>(std::optional<T>());
  }
  const auto made = T::create(*v).value;
  return made ? std::optional<std::optional<T>>(made) : std::nullopt;
}

// A ledger amount as the API's Cents (balances, posting lines). nullopt only beyond ±10^18,
// which no balance reaches.
std::optional<ledger_api::Cents> cents(ledger::Amount amount);

// The error when Funds that must share `unit` don't (a withdrawal's fee in another currency than
// its funds). A null pointer is an absent optional field and is skipped.
template<class... F>
std::optional<std::string> sameUnit(const ledger::Unit& unit, const std::shared_ptr<const F>&... others)
{
  const bool same = ((!others || unitOf(*others) == unit) && ...);
  return same ? std::nullopt : std::optional<std::string>("every amount of the request must be in the same money type and currency (" + unit.toString() + ")");
}

// A provider's clearing account ref: its name ("Skrill").
std::string providerRef(ledger_api::PaymentProvider provider);
// The API's view of a ledger account key: its type, owner, unit and ref. nullptr only if the model
// refuses it (an empty ref where one is required).
std::shared_ptr<Account> accountOf(const ledger::AccountKey& key);

// Who posts and why: this service, the platform's reason, and staff's actor and comment.
ledger::templates::Meta
meta(ledger_api::UpdateBalanceReason reason, std::optional<std::string> actor = std::nullopt, std::optional<std::string> comment = std::nullopt);

// A posting's outcome as one item's Receipt: Posted (the entry and the balances it left),
// AlreadyPosted (the first entry), NothingToPost (no entry), or the refusal with its error.
Receipt answer(const ledger::PostOutcome& out);
// A template that checks what the model can't (a hand's results must sum to zero): Invalid with
// its error, else the posting's answer.
Receipt answer(const ledger::Result<ledger::JournalEntrySpec>& spec);
// An item the handler refuses before posting (Invalid, PreconditionFailed, Unavailable).
Receipt refused(ledger::PostingResult result, const std::string& why);

// A batch: every item posted on its own, in order, one Receipt each. The HTTP answer is 200 with
// the list (`Result::ok`, the endpoint's declared 200); what happened to an item is in its Receipt.
template<typename Result, typename Model, typename Post>
Result each(const std::vector<std::shared_ptr<Model>>& items, Post&& post)
{
  std::vector<Receipt> receipts;
  receipts.reserve(items.size());
  for (const auto& item : items)
  {
    receipts.push_back(post(*item));
  }
  return Result::ok(receipts);
}

// The legs of the casino callbacks a rollback names (their entries are found by the callback id
// link). `missing` is the first id no entry has; `unavailable` says why the ledger couldn't be read.
struct CasinoLegs
{
  std::vector<ledger::templates::casino::RolledBack> legs = {};
  std::vector<ledger::JournalEntryId> entries             = {}; // the callbacks' entries: a rollback acts on each once
  std::string missing                                     = {};
  std::optional<std::string> unavailable                  = std::nullopt;
};

CasinoLegs casinoLegs(const std::vector<std::string>& callbackIds);

// A read: the model, or why the ledger couldn't give it. A handler answers the first with its
// 200, `unavailable` (the database is down or busy) with its 503 and `missing` with its 404.
// A stored value the API can't show is a bug: it throws, and boxpp answers 500.
template<typename T>
struct Read
{
  std::shared_ptr<T> model;
  std::optional<std::string> unavailable;
  std::optional<std::string> missing;

  static Read of(const boxpp::CreateResult<T>& made)
  {
    if (!made.model)
    {
      throw std::logic_error("a stored value its API model refuses: " + made.error.value_or("no model"));
    }
    return Read{.model = made.model, .unavailable = std::nullopt, .missing = std::nullopt};
  }

  static Read unavailableBecause(std::string why)
  {
    return Read{.model = nullptr, .unavailable = std::move(why), .missing = std::nullopt};
  }

  static Read missingBecause(std::string why)
  {
    return Read{.model = nullptr, .unavailable = std::nullopt, .missing = std::move(why)};
  }
};

Read<PlayerBalances> playerBalances(const ledger_api::PlayerId& player);
Read<WithdrawalRevision> withdrawalRevision(const ledger_api::PlayerId& player);
Read<JournalEntry> journalEntry(ledger::JournalEntryId id);

// chron/reconcile: one reconciliation run, its violations logged.
boxpp::ChronResult reconcile();

// A flat JSON object of strings, for an entry's metadata.
std::string jsonObject(std::initializer_list<std::pair<const char*, std::string>> fields);

// A posting's outcome as a RabbitMQ answer: an EntryPosted to publish; a refused event is nacked
// (it needs a person, not a retry loop); an Unavailable one is requeued (postings are idempotent,
// so it is safe to deliver again).
boxpp::RmqResult<EntryPosted> published(const ledger::PostOutcome& out, const std::string& idempotencyKey);

} // namespace ledger_service
