#include "src/Ledger.hpp"

#include "ledger/reconcile/reconciler.h"
#include "ledger/storage/postgres_storage.h"
#include "ledger/templates/chart.h"

#include <algorithm>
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

// Before start(): a ledger with nothing to run on refuses everything, as values.
ledger::Ledger& inert() noexcept
{
  static ledger::Ledger ledger{nullptr, nullptr};
  return ledger;
}

std::string why(const ledger::StorageFailure& f) noexcept
{
  return ledger_api::toStringStd(f.fault) + ": " + f.message;
}

// An account's key by its row id, for the answers that name accounts.
ledger::ReadResult<std::optional<ledger::AccountKey>> keyOf(ledger::AccountId id) noexcept
{
  using R = ledger::ReadResult<std::optional<ledger::AccountKey>>;
  if (!runtime)
  {
    return R::fail(ledger::StorageFault::Failed, "the ledger is not started");
  }
  const auto stored = runtime->storage->account(id);
  if (!stored.ok())
  {
    return R::fail(*stored.failure);
  }
  return R::of(stored.value ? std::optional<ledger::AccountKey>(stored.value->key) : std::nullopt);
}

std::vector<AccountBalance> balancesOf(const std::map<ledger::AccountKey, ledger::Amount>& touched) noexcept
{
  std::vector<AccountBalance> out;
  for (const auto& [key, balance] : touched)
  {
    const auto view = accountOf(key);
    if (!view)
    {
      continue;
    }
    // Whether the posting closed it; a failed read answers "open", the balance is the posting's.
    const auto stored = engine().account(key);
    const bool open   = !stored.ok() || !stored.value || stored.value->open;
    const auto amount = cents(balance);
    if (const auto made = amount ? AccountBalanceValidator::create(*amount, open, view) : AccountBalanceValidator::CreateResult{}; made.model)
    {
      out.push_back(*made.model);
    }
  }
  return out;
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
    [&service]() -> ledger::pg::Lease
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

  const auto diffs = storage->verifyCatalog(*catalog);
  if (!diffs.ok())
  {
    spdlog::error("[ledger] can't read the catalog tables of postgres 'ledger': {}", why(*diffs.failure));
    return false;
  }
  if (!diffs.value.empty())
  {
    for (const auto& d : diffs.value)
    {
      spdlog::error("[ledger] catalog differs from the chart: {}", d);
    }
    spdlog::error("[ledger] refusing to start: run the migrations (db/ledger/migrations) that match this build");
    return false;
  }

  runtime = std::make_unique<Runtime>(Runtime{
    .catalog = catalog,
    .storage = storage,
    .ledger  = std::make_unique<ledger::Ledger>(catalog, storage, ledger::LedgerOptions{.maxRetries = 10}),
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

std::string providerRef(ledger_api::PaymentProvider provider) noexcept
{
  return ledger_api::toStringStd(provider);
}

std::optional<ledger_api::Cents> cents(const ledger::Amount amount) noexcept
{
  return ledger_api::Cents::create(amount).value;
}

std::shared_ptr<Account> accountOf(const ledger::AccountKey& key) noexcept
{
  return AccountValidator::create(key.type, key.owner, key.ref, MoneyConfigValidator::create(key.unit.moneyType, key.unit.currency).model).model;
}

ledger::templates::Meta meta(ledger_api::UpdateBalanceReason reason, std::optional<std::string> actor, std::optional<std::string> comment) noexcept
{
  return ledger::templates::Meta{
    .service = kServiceName,
    .reason  = reason,
    .actor   = std::move(actor),
    .comment = std::move(comment),
  };
}

namespace
{
Receipt receipt(ledger::PostingResult result, ledger::JournalEntryId entry, std::vector<AccountBalance> balances, std::optional<std::string> error) noexcept
{
  auto made = ReceiptValidator::create(result, entry, error, balances);
  if (!made.model)
  {
    // A Receipt the model refuses (it has no constraints that a posting could break) is a bug.
    boxpp::fatal("Receipt: " + made.error.value_or("not created"));
  }
  return *made.model;
}
} // namespace

Receipt answer(const ledger::PostOutcome& out) noexcept
{
  switch (out.result)
  {
    case ledger::PostingResult::Posted:
      return receipt(out.result, out.entryId, balancesOf(out.balances), std::nullopt);
    case ledger::PostingResult::AlreadyPosted:
      return receipt(out.result, out.entryId, {}, std::nullopt);
    case ledger::PostingResult::NothingToPost:
      return receipt(out.result, 0, {}, std::nullopt);
    case ledger::PostingResult::RetryTransaction:
      // Only postInTransaction answers it; for this service it means the database stayed busy.
      return refused(ledger::PostingResult::Unavailable, out.message);
    default:
      return refused(out.result, out.message);
  }
}

Receipt answer(const ledger::Result<ledger::JournalEntrySpec>& spec) noexcept
{
  return spec.ok() ? answer(engine().post(*spec.value)) : refused(ledger::PostingResult::Invalid, spec.error);
}

Receipt refused(ledger::PostingResult result, const std::string& why) noexcept
{
  const std::string error = ledger_api::toStringStd(result) + (why.empty() ? "" : ": " + why);
  return receipt(result, 0, {}, error);
}

CasinoLegs casinoLegs(const std::vector<std::string>& callbackIds) noexcept
{
  CasinoLegs out;
  std::optional<std::string> unreadable; // a key read that failed inside legsOf
  const auto key = [&unreadable](ledger::AccountId id) -> std::optional<ledger::AccountKey>
  {
    const auto k = keyOf(id);
    if (!k.ok() && !unreadable)
    {
      unreadable = why(*k.failure);
    }
    return k.ok() ? k.value : std::nullopt;
  };
  for (const auto& id : callbackIds)
  {
    const auto entries = engine().entriesByLink(ledger::Link{
      .type = ledger::LinkType::AggregatorTx,
      .ref  = id,
    });
    if (!entries.ok())
    {
      return CasinoLegs{.unavailable = why(*entries.failure)};
    }
    // The callback's own entry is the one whose idempotency key is the callback (a rollback links
    // its targets too).
    const auto own = std::find_if(entries.value.begin(),
                                  entries.value.end(),
                                  [&](const auto& e)
                                  {
                                    return e.idempotencyKey == "casino:" + id;
                                  });
    if (own == entries.value.end())
    {
      return CasinoLegs{.missing = id};
    }
    for (const auto& leg : ledger::templates::casino::legsOf(*own, key))
    {
      out.legs.push_back(leg);
    }
    out.entries.push_back(own->id);
    if (unreadable)
    {
      return CasinoLegs{.unavailable = unreadable};
    }
  }
  return out;
}

std::string storedValueRefused(const std::string& what) noexcept
{
  spdlog::error("[ledger] {}", what);
  return what;
}

Read<PlayerBalances> playerBalances(const ledger_api::PlayerId& player) noexcept
{
  const auto balances = engine().balancesOf(ledger::OwnerType::Player, player.value());
  if (!balances.ok())
  {
    return Read<PlayerBalances>::unavailableBecause(why(*balances.failure));
  }
  std::vector<AccountBalance> accounts;
  for (const auto& a : balances.value)
  {
    const auto account = accountOf(a.key);
    if (!account)
    {
      continue;
    }
    const auto amount = cents(a.balance);
    if (const auto made = amount ? AccountBalanceValidator::create(*amount, a.open, account) : AccountBalanceValidator::CreateResult{}; made.model)
    {
      accounts.push_back(*made.model);
    }
  }
  return Read<PlayerBalances>::of(PlayerBalancesValidator::create(player, accounts));
}

Read<WithdrawalRevision> withdrawalRevision(const ledger_api::PlayerId& player) noexcept
{
  const auto revision = engine().latestEntryOf(player.value(), ledger::AccountType::PlayerPendingWithdrawal, ledger::JournalTemplate::WithdrawalRequested);
  return revision.ok() ? Read<WithdrawalRevision>::of(WithdrawalRevisionValidator::create(player, revision.value.value_or(0)))
                       : Read<WithdrawalRevision>::unavailableBecause(why(*revision.failure));
}

Read<JournalEntry> journalEntry(ledger::JournalEntryId id) noexcept
{
  using R           = Read<JournalEntry>;
  const auto stored = engine().entry(id);
  if (!stored.ok())
  {
    return R::unavailableBecause(why(*stored.failure));
  }
  if (!stored.value)
  {
    return R::missingBecause("no journal entry " + std::to_string(id));
  }
  const ledger::JournalEntryRecord& entry = *stored.value;

  // Transfers and postings name accounts by row id; the answer names them by what they are.
  std::map<ledger::AccountId, std::shared_ptr<Account>> accounts;
  for (const auto& t : entry.transfers)
  {
    for (const auto aid : {t.fromId, t.toId})
    {
      if (accounts.count(aid))
      {
        continue;
      }
      const auto key = keyOf(aid);
      if (!key.ok())
      {
        return R::unavailableBecause(why(*key.failure));
      }
      const auto view = key.value ? accountOf(*key.value) : nullptr;
      if (!view)
      {
        return R::unavailableBecause(storedValueRefused("account " + std::to_string(aid) + " of entry " + std::to_string(id) + " has no protocol view"));
      }
      accounts.emplace(aid, view);
    }
  }
  std::vector<TransferLine> transfers;
  for (const auto& t : entry.transfers)
  {
    // Every account of the transfers is in `accounts` (filled above).
    const auto from   = accounts.find(t.fromId);
    const auto to     = accounts.find(t.toId);
    const auto amount = cents(t.amount);
    if (const auto made = amount && from != accounts.end() && to != accounts.end() ? TransferLineValidator::create(*amount, from->second, to->second)
                                                                                   : TransferLineValidator::CreateResult{};
        made.model)
    {
      transfers.push_back(*made.model);
    }
  }
  std::vector<PostingLine> postings;
  for (const auto& p : entry.postings)
  {
    const auto it = accounts.find(p.accountId);
    if (it == accounts.end())
    {
      return R::unavailableBecause(
        storedValueRefused("posting on account " + std::to_string(p.accountId) + " outside entry " + std::to_string(id) + "'s transfers"));
    }
    const auto amount = cents(p.amount);
    const auto after  = cents(p.balanceAfter);
    if (const auto made = amount && after ? PostingLineValidator::create(p.seq, *amount, *after, it->second) : PostingLineValidator::CreateResult{}; made.model)
    {
      postings.push_back(*made.model);
    }
  }
  const auto entryId  = ledger_api::EntryId::create(entry.id).value;
  const auto key      = optionalAs<ledger_api::IdempotencyKey>(entry.idempotencyKey);
  const auto reverses = optionalAs<ledger_api::EntryId>(entry.reverses);
  const auto actor    = optionalAs<ledger_api::Actor>(entry.actor);
  const auto comment  = optionalAs<ledger_api::Comment>(entry.comment);
  if (!entryId || !key || !reverses || !actor || !comment)
  {
    return R::unavailableBecause(storedValueRefused("journal entry " + std::to_string(id) + " holds a value its API type refuses"));
  }
  return R::of(JournalEntryValidator::create(
    *entryId, entry.templ.id, entry.templ.version, entry.reason, entry.service, *key, *reverses, *actor, *comment, transfers, postings));
}

boxpp::ChronResult reconcile() noexcept
{
  if (!runtime)
  {
    return boxpp::ChronResult::error("the ledger is not started");
  }
  ledger::Reconciler reconciler(*runtime->catalog, *runtime->storage);
  const auto report = reconciler.run();
  if (report.clean())
  {
    spdlog::info("[ledger] reconciled: {} accounts, {} postings, {} entries — clean", report.accountsChecked, report.postingsChecked, report.entriesChecked);
    return boxpp::ChronResult::ok();
  }
  std::uint64_t shown = 0; // the first 20
  for (const auto& v : report.violations)
  {
    if (shown++ == 20)
    {
      break;
    }
    spdlog::error("[ledger] {} violated on #{}: {}", v.invariant, v.subject, v.message);
  }
  if (report.error)
  {
    spdlog::error("[ledger] reconciliation stopped: {}", *report.error);
  }
  return boxpp::ChronResult::error(report.error ? "reconciliation stopped: " + *report.error
                                                : std::to_string(report.violations.size()) + " invariant violation(s)");
}

std::string jsonObject(std::initializer_list<std::pair<const char*, std::string>> fields) noexcept
{
  std::string out = "{";
  for (const auto& [name, value] : fields)
  {
    if (out.size() > 1)
    {
      out += ",";
    }
    out += "\"" + std::string(name) + "\":\"";
    for (const char ch : value)
    {
      if (ch == '"' || ch == '\\')
      {
        out += '\\';
      }
      if (static_cast<std::uint8_t>(ch) >= 0x20)
      {
        out += ch;
      }
    }
    out += "\"";
  }
  return out + "}";
}

boxpp::RmqResult<EntryPosted> published(const ledger::PostOutcome& out, const std::string& idempotencyKey) noexcept
{
  const std::string why = ledger_api::toStringStd(out.result) + ": " + out.message;
  switch (out.result)
  {
    case ledger::PostingResult::Posted:
      return boxpp::RmqResult<EntryPosted>(EntryPostedValidator::create(out.entryId, ledger::PostingResult::Posted, idempotencyKey).model);
    case ledger::PostingResult::AlreadyPosted:
      return boxpp::RmqResult<EntryPosted>(EntryPostedValidator::create(out.entryId, ledger::PostingResult::AlreadyPosted, idempotencyKey).model);
    case ledger::PostingResult::Unavailable:
    case ledger::PostingResult::RetryTransaction:
      return boxpp::RmqResult<EntryPosted>::makeRetry(why);
    default:
      spdlog::error("[ledger] payment event {} refused: {}", idempotencyKey, why);
      return boxpp::RmqResult<EntryPosted>::makeError(why);
  }
}

} // namespace ledger_service
