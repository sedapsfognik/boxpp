#pragma once

// The ledger inside the service: the engine (ledger/), built in onInit() over boxpp's pool for the
// `ledger` PostgreSQL database, and the one place a posting's outcome becomes an HTTP or RabbitMQ
// answer and a ledger read becomes the API's model. The engine and the templates speak the
// protocol's models already, so this is glue only: a Receipt is the PostingOutcome's ancestor, an
// AccountBalance or an Account the stored AccountData's.

#include "generated/cpp/models/JournalEntry.hpp"
#include "generated/cpp/models/PlayerBalances.hpp"
#include "generated/cpp/models/Receipt.hpp"
#include "generated/cpp/models/WithdrawalRevision.hpp"
#include "generated/cpp/models/rmq/EntryPosted.hpp"
#include "generated/cpp/service/LedgerService/LedgerService.hpp"
#include "generated/cpp/types/JournalEntryId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/RefId.hpp"
#include "ledger/engine/Ledger.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/chron/ChronResult.hpp>
#include <boxpp/service/rmq/RmqResult.hpp>

namespace ledger_service
{

// onInit(): the engine over the `ledger` database, posting as "ledger_service". Refuses (false) when
// the chart has errors or the database's catalog tables differ from it — a posting would otherwise
// use ids the database disagrees on.
bool start(LedgerService& service) noexcept;
// onShutdown().
void stop() noexcept;

// The engine. Before start() (or after stop()) it is a ledger without storage: every posting is
// Invalid and every read Failed, so nothing here throws.
ledger::Ledger& engine() noexcept;

// A posting's outcome as one item's Receipt (its ancestor): Posted with the balances it left,
// AlreadyPosted with the first journal entry, NothingToPost, or the refusal with its words.
// RetryTransaction (only postInTransaction answers it) means the database stayed busy: Unavailable.
Receipt answer(const PostingOutcome& outcome) noexcept;
// A template's journal entry, posted; its refusal is Invalid.
Receipt answer(const ledger::Result<ledger::JournalEntrySpec>& spec) noexcept;
// An item the handler refuses before posting (Invalid, PreconditionFailed, Unavailable).
Receipt refused(ledger::PostingResult result, const std::string& why) noexcept;

// A batch: every item posted on its own, in order, one Receipt each. The HTTP answer is 200 with
// the list (`Result::ok`, the endpoint's declared 200); what happened to an item is in its Receipt.
// `post` doesn't throw (the handler is noexcept).
template<typename Result, typename Model, typename Post>
Result each(const std::vector<std::shared_ptr<Model>>& items, Post&& post) noexcept
{
  std::vector<Receipt> receipts;
  receipts.reserve(items.size());
  for (const auto& item : items)
  {
    receipts.push_back(item ? post(*item) : refused(ledger::PostingResult::Invalid, "an empty item"));
  }
  return Result::ok(receipts);
}

// The legs of the casino callbacks a rollback names (their journal entries are found by the
// callback id link). `missing` is the first id no journal entry has; `unavailable` says why the
// ledger couldn't be read.
struct CasinoLegs
{
  std::vector<RolledBack> legs                = {};
  std::vector<ledger::JournalEntryId> entries = {}; // the callbacks' journal entries: a rollback acts on each once
  std::string missing                         = {};
  std::optional<std::string> unavailable      = std::nullopt;
};

CasinoLegs casinoLegs(const std::vector<ledger_api::RefId>& callbackIds) noexcept;

// A read: the API's model, or why there is none. A handler answers the model with its 200,
// `missing` (nothing has the id asked for) with its 404 and otherwise `unavailable` (the database is
// down or busy, or holds a row the API can't show) with its 503.
template<typename T>
struct Read
{
  std::optional<T> model             = std::nullopt;
  std::optional<std::string> missing = std::nullopt;
  std::string unavailable            = {};
};

Read<PlayerBalances> playerBalances(const ledger_api::PlayerId& player) noexcept;
Read<WithdrawalRevision> withdrawalRevision(const ledger_api::PlayerId& player) noexcept;
Read<JournalEntry> journalEntry(const ledger_api::JournalEntryId& id) noexcept;

// chron/reconcile: one reconciliation run, its violations logged.
boxpp::ChronResult reconcile() noexcept;

// A posting's outcome as a RabbitMQ answer: an EntryPosted to publish; a refused event is nacked
// (it needs a person, not a retry loop); an Unavailable one is requeued (postings are idempotent,
// so it is safe to deliver again).
boxpp::RmqResult<EntryPosted> published(const PostingOutcome& outcome, const std::string& idempotencyKey) noexcept;

} // namespace ledger_service
