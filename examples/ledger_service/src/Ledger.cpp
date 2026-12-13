#include "src/Ledger.hpp"

#include "generated/cpp/models/JournalEntryValidator.hpp"
#include "generated/cpp/models/PlayerBalancesValidator.hpp"
#include "generated/cpp/models/PostingLineValidator.hpp"
#include "generated/cpp/models/ReceiptValidator.hpp"
#include "generated/cpp/models/TransferLineValidator.hpp"
#include "generated/cpp/models/WithdrawalRevisionValidator.hpp"
#include "generated/cpp/models/core/LedgerOptionsValidator.hpp"
#include "generated/cpp/models/core/PostingOutcomeValidator.hpp"
#include "generated/cpp/models/rmq/EntryPostedValidator.hpp"
#include "generated/cpp/models/storage/AccountDataValidator.hpp"
#include "generated/cpp/types/ServiceName.hpp"
#include "ledger/reconcile/reconciler.h"
#include "ledger/storage/postgres_storage.h"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <memory>
#include <vector>

#include <boxpp/fatal.hpp>
#include <boxpp/service/PostgresClient.hpp>
#include <spdlog/spdlog.h>

namespace ledger_service
{

namespace
{

// The engine and what it runs on, for the service's lifetime (onInit → onShutdown).
struct Runtime
{
  std::shared_ptr<ledger::Catalog> catalog;
  std::shared_ptr<ledger::pg::PostgresStorage> storage;
  std::unique_ptr<ledger::Ledger> ledger;
};

std::unique_ptr<Runtime> runtime;

// How the engine runs here: "ledger_service" on every journal entry it posts, and a database that
// stays busy retried 10 times.
LedgerOptions options() noexcept
{
  const auto service = ledger_api::ServiceName::create("ledger_service").value;
  if (!service)
  {
    boxpp::fatal("ledger_service is not a ServiceName");
  }
  return ledger::certain(LedgerOptionsValidator::create({
                           .service     = *service,
                           .max_retries = 10,
                         }),
                         "the ledger's options");
}

// Before start(): a ledger with nothing to run on refuses everything, as values.
ledger::Ledger& inert() noexcept
{
  static ledger::Ledger ledger{nullptr, nullptr, options()};
  return ledger;
}

std::string why(const StorageFailure& f) noexcept
{
  return ledger_api::toStringStd(f.fault()) + ": " + f.message().value();
}

// The words of a posting's refusal, or "".
std::string wordsOf(const PostingOutcome& outcome) noexcept
{
  return outcome.error() ? outcome.error()->value() : std::string();
}

// A stored row the API can't show: only a corrupt database (or a bug) makes one. Logged; a read
// answers it as unavailable (a handler can't answer 500).
std::string corrupt(const std::string& what) noexcept
{
  spdlog::error("[ledger] {}", what);
  return what;
}

// An account by its row id (the journal names accounts by id), committed data.
ledger::ReadResult<std::optional<AccountData>> storedAccount(const ledger::AccountId& id) noexcept
{
  return runtime ? runtime->storage->account(id)
                 : ledger::ReadResult<std::optional<AccountData>>::fail(ledger::StorageFault::Failed, "the ledger is not started");
}

} // namespace

bool start(LedgerService& service) noexcept
{
  const auto catalog = ledger::chart::standardCatalog();
  if (!catalog)
  {
    spdlog::error("[ledger] no chart");
    return false;
  }
  if (!catalog->ok())
  {
    for (const auto& e : catalog->errors())
    {
      spdlog::error("[ledger] chart error: {}", e);
    }
    return false;
  }
  // Every storage transaction borrows a connection from boxpp's pool for the `ledger` database;
  // the guard returns it when the transaction (or read) is done. A pool that isn't connected
  // lends nothing: a Lease without a connection, which the storage answers as Failed.
  const auto storage = std::make_shared<ledger::pg::PostgresStorage>(
    [&service]() noexcept -> ledger::pg::Lease
    {
      auto guard = service.ledgerPostgres().acquireConnection();
      if (!guard)
      {
        return ledger::pg::Lease{};
      }
      const auto held = std::make_shared<boxpp::PostgresConnectionGuard>(std::move(*guard));
      return ledger::pg::Lease{
        .conn = &**held,
        .hold = held,
      };
    });

  const auto verified     = storage->verifyCatalog(*catalog);
  const auto* const diffs = ledger::valueOf(verified);
  if (!diffs)
  {
    spdlog::error("[ledger] can't read the catalog tables of postgres 'ledger': {}", why(ledger::failureOf(verified)));
    return false;
  }
  if (!diffs->empty())
  {
    for (const auto& d : *diffs)
    {
      spdlog::error("[ledger] catalog differs from the chart: {}", d);
    }
    spdlog::error("[ledger] refusing to start: run the migrations (db/ledger/migrations) that match this build");
    return false;
  }

  runtime = std::make_unique<Runtime>(Runtime{
    .catalog = catalog,
    .storage = storage,
    .ledger  = std::make_unique<ledger::Ledger>(catalog, storage, options()),
  });
  spdlog::info("[ledger] chart in sync with postgres 'ledger': {} account types, {} templates", catalog->accountTypes().size(), catalog->templates().size());
  return true;
}

void stop() noexcept
{
  runtime.reset();
}

ledger::Ledger& engine() noexcept
{
  return runtime ? *runtime->ledger : inert();
}

Receipt answer(const PostingOutcome& outcome) noexcept
{
  return outcome.result() == ledger::PostingResult::RetryTransaction ? refused(ledger::PostingResult::Unavailable, wordsOf(outcome))
                                                                     : PostingOutcomeValidator::toReceipt(outcome);
}

Receipt answer(const ledger::Result<ledger::JournalEntrySpec>& spec) noexcept
{
  return answer(engine().post(spec));
}

Receipt refused(const ledger::PostingResult result, const std::string& why) noexcept
{
  return ledger::certain(ReceiptValidator::create({
                           .result = result,
                           .error  = ledger::refusal(why.empty() ? ledger_api::toStringStd(result) : why),
                         }),
                         "a refused item's Receipt");
}

CasinoLegs casinoLegs(const std::vector<ledger_api::RefId>& callbackIds) noexcept
{
  CasinoLegs found;
  std::optional<std::string> unreadable; // the first account read that failed inside legsOf
  const auto accountOf = [&unreadable](const ledger::AccountId& id) noexcept -> std::optional<Account>
  {
    const auto stored         = storedAccount(id);
    const auto* const account = ledger::valueOf(stored);
    if (!account)
    {
      unreadable = unreadable ? unreadable : std::optional<std::string>(why(ledger::failureOf(stored)));
      return std::nullopt;
    }
    return *account ? std::optional<Account>(AccountDataValidator::toAccount(**account)) : std::nullopt;
  };
  for (const auto& callbackId : callbackIds)
  {
    const std::string& id = callbackId.value();
    const auto link       = ledger::templates::link(ledger::LinkType::AggregatorTx, id);
    if (!link.value)
    {
      return CasinoLegs{.missing = id}; // a ref no link can have: no journal entry has it
    }
    const auto read           = engine().journalEntriesByLink(*link.value);
    const auto* const entries = ledger::valueOf(read);
    if (!entries)
    {
      return CasinoLegs{.unavailable = why(ledger::failureOf(read))};
    }
    // The callback's own journal entry is the one keyed by the callback (a rollback links its
    // targets too).
    const auto own = std::find_if(entries->begin(),
                                  entries->end(),
                                  [&id](const JournalEntryData& e) noexcept
                                  {
                                    return e.idempotency_key() && e.idempotency_key()->value() == "casino:" + id;
                                  });
    if (own == entries->end())
    {
      return CasinoLegs{.missing = id};
    }
    const auto legs = ledger::templates::casino::legsOf(*own, accountOf);
    if (unreadable)
    {
      return CasinoLegs{.unavailable = unreadable};
    }
    found.legs.insert(found.legs.end(), legs.begin(), legs.end());
    found.entries.push_back(own->id());
  }
  return found;
}

Read<PlayerBalances> playerBalances(const ledger_api::PlayerId& player) noexcept
{
  const auto owner = ledger_api::OwnerId::create(player.value()).value;
  if (!owner)
  {
    return Read<PlayerBalances>{.unavailable = corrupt("player " + std::to_string(player.value()) + " is no OwnerId")};
  }
  const auto read            = engine().balancesOf(ledger::OwnerType::Player, *owner);
  const auto* const accounts = ledger::valueOf(read);
  if (!accounts)
  {
    return Read<PlayerBalances>{.unavailable = why(ledger::failureOf(read))};
  }
  std::vector<AccountBalance> balances;
  balances.reserve(accounts->size());
  std::transform(accounts->begin(), accounts->end(), std::back_inserter(balances), AccountDataValidator::toAccountBalance);
  return Read<PlayerBalances>{.model = ledger::certain(PlayerBalancesValidator::create({
                                                         .player_id = player,
                                                         .accounts  = balances,
                                                       }),
                                                       "a player's balances")};
}

Read<WithdrawalRevision> withdrawalRevision(const ledger_api::PlayerId& player) noexcept
{
  const auto owner = ledger_api::OwnerId::create(player.value()).value;
  if (!owner)
  {
    return Read<WithdrawalRevision>{.unavailable = corrupt("player " + std::to_string(player.value()) + " is no OwnerId")};
  }
  const auto read = engine().latestJournalEntryOf(*owner, ledger::AccountType::PlayerPendingWithdrawal, ledger::JournalTemplate::WithdrawalRequested);
  const auto* const revision = ledger::valueOf(read);
  if (!revision)
  {
    return Read<WithdrawalRevision>{.unavailable = why(ledger::failureOf(read))};
  }
  return Read<WithdrawalRevision>{.model = ledger::certain(WithdrawalRevisionValidator::create({
                                                             .player_id = player,
                                                             .revision  = *revision,
                                                           }),
                                                           "a withdrawal revision")};
}

Read<JournalEntry> journalEntry(const ledger_api::JournalEntryId& id) noexcept
{
  using R                 = Read<JournalEntry>;
  const std::string named = "journal entry " + std::to_string(id.value());
  const auto read         = engine().journalEntry(id);
  const auto* const found = ledger::valueOf(read);
  if (!found)
  {
    return R{.unavailable = why(ledger::failureOf(read))};
  }
  if (!*found)
  {
    return R{.missing = "no " + named};
  }
  const JournalEntryData& entry = **found;

  // Transfers and postings name accounts by row id; the answer names them by what they are.
  std::map<ledger::AccountId, Account> accounts;
  for (const auto& t : entry.transfers())
  {
    for (const auto& accountId : {t.from_account_id(), t.to_account_id()})
    {
      if (accounts.find(accountId) != accounts.end())
      {
        continue;
      }
      const auto stored         = storedAccount(accountId);
      const auto* const account = ledger::valueOf(stored);
      if (!account)
      {
        return R{.unavailable = why(ledger::failureOf(stored))};
      }
      if (!*account)
      {
        return R{.unavailable = corrupt(named + " names account " + std::to_string(accountId.value()) + ", which isn't stored")};
      }
      accounts.emplace(accountId, AccountDataValidator::toAccount(**account));
    }
  }
  std::vector<TransferLine> transfers;
  for (const auto& t : entry.transfers())
  {
    // Every account of the transfers is in `accounts` (filled above).
    transfers.push_back(ledger::certain(TransferLineValidator::create({
                                          .from      = accounts.at(t.from_account_id()),
                                          .to        = accounts.at(t.to_account_id()),
                                          .amount    = t.amount(),
                                          .group_ref = t.group_ref(),
                                        }),
                                        "a stored transfer's line"));
  }
  std::vector<PostingLine> postings;
  for (const auto& p : entry.postings())
  {
    const auto account = accounts.find(p.account_id());
    if (account == accounts.end())
    {
      return R{.unavailable = corrupt(named + " posts to account " + std::to_string(p.account_id().value()) + " outside its transfers")};
    }
    postings.push_back(ledger::certain(PostingLineValidator::create({
                                         .account       = account->second,
                                         .seq           = p.seq(),
                                         .amount        = p.amount(),
                                         .balance_after = p.balance_after(),
                                       }),
                                       "a stored posting's line"));
  }
  // The stored journal entry is a valid model, so its fields already have the API's types.
  return R{.model = ledger::certain(JournalEntryValidator::create({
                                      .template_id               = entry.template_id(),
                                      .template_version          = entry.template_version(),
                                      .reason_id                 = entry.reason_id(),
                                      .service                   = entry.service(),
                                      .idempotency_key           = entry.idempotency_key(),
                                      .reverses_journal_entry_id = entry.reverses_journal_entry_id(),
                                      .actor                     = entry.actor(),
                                      .comment                   = entry.comment(),
                                      .id                        = entry.id(),
                                      .transfers                 = transfers,
                                      .postings                  = postings,
                                    }),
                                    "a stored journal entry")};
}

boxpp::ChronResult reconcile() noexcept
{
  if (!runtime)
  {
    return boxpp::ChronResult::error("the ledger is not started");
  }
  ledger::Reconciler reconciler(*runtime->catalog, *runtime->storage);
  const auto report = reconciler.run();
  if (ledger::clean(report))
  {
    spdlog::info("[ledger] reconciled: {} accounts, {} postings, {} journal entries — clean",
                 report.accounts_checked(),
                 report.postings_checked(),
                 report.journal_entries_checked());
    return boxpp::ChronResult::ok();
  }
  std::uint64_t shown = 0; // the first 20
  for (const auto& v : report.violations())
  {
    if (shown++ == 20)
    {
      break;
    }
    spdlog::error("[ledger] {} violated on #{}: {}", v.invariant().value(), v.subject(), v.message().value());
  }
  if (report.error())
  {
    spdlog::error("[ledger] reconciliation stopped: {}", report.error()->value());
  }
  return boxpp::ChronResult::error(report.error() ? "reconciliation stopped: " + report.error()->value()
                                                  : std::to_string(report.violations().size()) + " invariant violation(s)");
}

boxpp::RmqResult<EntryPosted> published(const PostingOutcome& outcome, const std::string& idempotencyKey) noexcept
{
  const std::string why = ledger_api::toStringStd(outcome.result()) + ": " + wordsOf(outcome);
  switch (outcome.result())
  {
    case ledger::PostingResult::Posted:
    case ledger::PostingResult::AlreadyPosted:
    {
      const auto key = ledger_api::IdempotencyKey::create(idempotencyKey).value;
      if (!key)
      {
        return boxpp::RmqResult<EntryPosted>::makeError("idempotency key refused: " + why);
      }
      return boxpp::RmqResult<EntryPosted>(EntryPostedValidator::create({
                                                                          .journal_entry_id = outcome.journal_entry_id(),
                                                                          .result           = outcome.result(),
                                                                          .idempotency_key  = *key,
                                                                        })
                                             .model);
    }
    case ledger::PostingResult::Unavailable:
    case ledger::PostingResult::RetryTransaction:
      return boxpp::RmqResult<EntryPosted>::makeRetry(why);
    default:
      spdlog::error("[ledger] payment event {} refused: {}", idempotencyKey, why);
      return boxpp::RmqResult<EntryPosted>::makeError(why);
  }
}

} // namespace ledger_service
