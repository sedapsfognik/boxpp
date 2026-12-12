#include "src/Ledger.hpp"

#include "ledger/reconcile/reconciler.h"
#include "ledger/storage/postgres_storage.h"
#include "ledger/storage/rows.h"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <map>
#include <memory>
#include <vector>

#include <boxpp/fatal.hpp>
#include <boxpp/safe.hpp>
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
  return R::of(stored.value ? std::optional<ledger::AccountKey>(ledger::rows::key(*stored.value)) : std::nullopt);
}

// The API's view of an account with its balance and status. nullptr only if the model refuses it
// (a ref longer than an AccountRef, a balance beyond Cents).
std::shared_ptr<AccountBalance> accountBalanceOf(const ledger::AccountKey& key, ledger::Amount balance, bool open) noexcept
{
  const auto owner  = ledger_api::OwnerId::create(key.owner).value;
  const auto ref    = ledger_api::AccountRef::create(key.ref).value;
  const auto amount = cents(balance);
  if (!owner || !ref || !amount)
  {
    return nullptr;
  }
  return AccountBalanceValidator::create(
           key.unit.moneyType, key.unit.currency, key.type, *owner, *ref, *amount, open ? ledger_api::AccountStatus::Open : ledger_api::AccountStatus::Closed)
    .model;
}

std::vector<AccountBalance> balancesOf(const std::map<ledger::AccountKey, ledger::Amount>& touched) noexcept
{
  std::vector<AccountBalance> out;
  for (const auto& [key, balance] : touched)
  {
    // Whether the posting closed it; a failed read answers "open", the balance is the posting's.
    const auto stored = engine().account(key);
    const bool open   = !stored.ok() || !stored.value || stored.value->open;
    if (const auto made = accountBalanceOf(key, balance, open))
    {
      out.push_back(*made);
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
  const auto owner = ledger_api::OwnerId::create(key.owner).value;
  const auto ref   = ledger_api::AccountRef::create(key.ref).value;
  if (!owner || !ref)
  {
    return nullptr;
  }
  return AccountValidator::create(key.unit.moneyType, key.unit.currency, key.type, *owner, *ref).model;
}

std::optional<ledger_api::EntryId> entryIdOf(ledger::JournalEntryId id) noexcept
{
  return ledger_api::EntryId::create(id).value;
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
// Why an operation was refused, as the API's Refusal (at most 1024 characters): a longer message is
// cut, so a refusal always has its words.
std::optional<ledger_api::Refusal> refusalOf(const std::optional<std::string>& why) noexcept
{
  if (!why)
  {
    return std::nullopt;
  }
  if (auto whole = ledger_api::Refusal::create(*why).value)
  {
    return whole;
  }
  if (auto cut = ledger_api::Refusal::create(std::string(boxpp::slice(*why, 0, 1000)) + "...").value)
  {
    return cut;
  }
  return ledger_api::Refusal::create("refused").value;
}

Receipt receipt(ledger::PostingResult result,
                std::optional<ledger_api::EntryId> entryId,
                std::vector<AccountBalance> balances,
                std::optional<std::string> error) noexcept
{
  auto made = ReceiptValidator::create(result, entryId, refusalOf(error), balances);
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
      return receipt(out.result, entryIdOf(out.entryId), balancesOf(out.balances), std::nullopt);
    case ledger::PostingResult::AlreadyPosted:
      return receipt(out.result, entryIdOf(out.entryId), {}, std::nullopt);
    case ledger::PostingResult::NothingToPost:
      return receipt(out.result, std::nullopt, {}, std::nullopt);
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
  return receipt(result, std::nullopt, {}, error);
}

CasinoLegs casinoLegs(const std::vector<ledger_api::RefId>& callbackIds) noexcept
{
  CasinoLegs out;
  std::optional<std::string> unreadable; // a key read that failed inside legsOf
  const auto key = [&unreadable](ledger::AccountId id) noexcept -> std::optional<ledger::AccountKey>
  {
    const auto k = keyOf(id);
    if (!k.ok() && !unreadable)
    {
      unreadable = why(*k.failure);
    }
    return k.ok() ? k.value : std::nullopt;
  };
  for (const auto& callbackId : callbackIds)
  {
    const std::string& id = callbackId.value();
    const auto entries    = engine().entriesByLink(ledger::Link{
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
                                  [&](const StoredEntry::CPtr& e) noexcept
                                  {
                                    return e && e->idempotency_key() && e->idempotency_key()->value() == "casino:" + id;
                                  });
    if (own == entries.value.end() || !*own)
    {
      return CasinoLegs{.missing = id};
    }
    const StoredEntry& entry = **own;
    for (const auto& leg : ledger::templates::casino::legsOf(entry, key))
    {
      out.legs.push_back(leg);
    }
    out.entries.push_back(entry.id().value());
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
    if (const auto made = accountBalanceOf(a.key, a.balance, a.open))
    {
      accounts.push_back(*made);
    }
  }
  return Read<PlayerBalances>::of(PlayerBalancesValidator::create(player, accounts));
}

Read<WithdrawalRevision> withdrawalRevision(const ledger_api::PlayerId& player) noexcept
{
  const auto revision = engine().latestEntryOf(player.value(), ledger::AccountType::PlayerPendingWithdrawal, ledger::JournalTemplate::WithdrawalRequested);
  return revision.ok() ? Read<WithdrawalRevision>::of(WithdrawalRevisionValidator::create(player, entryIdOf(revision.value.value_or(0))))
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
  const StoredEntry& entry = *stored.value;

  // Transfers and postings name accounts by row id; the answer names them by what they are.
  std::map<ledger::AccountId, std::shared_ptr<Account>> accounts;
  for (const auto& t : entry.transfers())
  {
    for (const ledger::AccountId aid : {t.from_account_id().value(), t.to_account_id().value()})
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
  for (const auto& t : entry.transfers())
  {
    // Every account of the transfers is in `accounts` (filled above).
    const auto from = accounts.find(t.from_account_id().value());
    const auto to   = accounts.find(t.to_account_id().value());
    if (const auto made = from != accounts.end() && to != accounts.end() ? TransferLineValidator::create(t.amount(), from->second, to->second)
                                                                         : TransferLineValidator::CreateResult{};
        made.model)
    {
      transfers.push_back(*made.model);
    }
  }
  std::vector<PostingLine> postings;
  for (const auto& p : entry.postings())
  {
    const ledger::AccountId account = p.account_id().value();
    const auto it                   = accounts.find(account);
    if (it == accounts.end())
    {
      return R::unavailableBecause(
        storedValueRefused("posting on account " + std::to_string(account) + " outside entry " + std::to_string(id) + "'s transfers"));
    }
    if (const auto made = PostingLineValidator::create(p.seq(), p.amount(), p.balance_after(), it->second); made.model)
    {
      postings.push_back(*made.model);
    }
  }
  // The stored entry is a valid model, so its fields already have the API's types.
  return R::of(JournalEntryValidator::create(entry.journal_template(),
                                             entry.template_version(),
                                             entry.reason(),
                                             entry.service(),
                                             entry.idempotency_key(),
                                             entry.reverses_entry_id(),
                                             entry.actor(),
                                             entry.comment(),
                                             entry.id(),
                                             transfers,
                                             postings));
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
  const auto key        = ledger_api::IdempotencyKey::create(idempotencyKey).value;
  switch (out.result)
  {
    case ledger::PostingResult::Posted:
    case ledger::PostingResult::AlreadyPosted:
      if (!key)
      {
        return boxpp::RmqResult<EntryPosted>::makeError("idempotency key refused: " + why);
      }
      return boxpp::RmqResult<EntryPosted>(EntryPostedValidator::create(entryIdOf(out.entryId), out.result, *key).model);
    case ledger::PostingResult::Unavailable:
    case ledger::PostingResult::RetryTransaction:
      return boxpp::RmqResult<EntryPosted>::makeRetry(why);
    default:
      spdlog::error("[ledger] payment event {} refused: {}", idempotencyKey, why);
      return boxpp::RmqResult<EntryPosted>::makeError(why);
  }
}

} // namespace ledger_service
