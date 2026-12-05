#include "src/Ledger.hpp"

#include "ledger/core/errors.h"
#include "ledger/templates/chart.h"

#include <spdlog/spdlog.h>

#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

namespace ledger_service
{

namespace
{

using Code = Pistache::Http::Code;

// The engine and what it runs on, for the service's lifetime (onInit → onShutdown).
struct Runtime
{
  std::shared_ptr<ledger::Catalog> catalog;
  std::shared_ptr<ledger::pg::PostgresStorage> storage;
  std::unique_ptr<ledger::Ledger> ledger;
};
std::unique_ptr<Runtime> runtime_;

Runtime& rt()
{
  if (!runtime_)
    throw std::logic_error("the ledger is not started (LedgerService::onInit)");
  return *runtime_;
}

template<typename E>
std::optional<E> enumOf(std::uint64_t value)
{
  using U = std::underlying_type_t<E>;
  if (value > std::numeric_limits<U>::max())
    return std::nullopt;
  return ledger_api::fromInt<E>(static_cast<U>(value));
}

std::vector<AccountBalance> balancesOf(const std::map<ledger::AccountKey, ledger::Amount>& touched)
{
  std::vector<AccountBalance> out;
  for (const auto& [key, balance] : touched)
  {
    const auto view = accountOf(key);
    if (!view)
      continue;
    const auto stored = engine().account(key);
    if (auto made = AccountBalanceValidator::create(balance, stored ? stored->open : true, view); made.model)
      out.push_back(*made.model);
  }
  return out;
}

} // namespace

bool start(LedgerService& service)
{
  auto r     = std::make_unique<Runtime>();
  r->catalog = ledger::chart::standardCatalog();
  // Every storage transaction borrows a connection from boxpp's pool for the `ledger` database;
  // the guard returns it when the transaction (or read) is done.
  r->storage = std::make_shared<ledger::pg::PostgresStorage>(
    [&service]
    {
      auto guard = std::make_shared<boxpp::PostgresConnectionGuard>(service.ledgerPostgres().acquireConnection());
      return ledger::pg::Lease{ &**guard, guard };
    });

  std::vector<std::string> diffs;
  try
  {
    diffs = r->storage->verifyCatalog(*r->catalog);
  }
  catch (const std::exception& e)
  {
    spdlog::error("[ledger] can't read the catalog tables of postgres 'ledger': {}", e.what());
    return false;
  }
  if (!diffs.empty())
  {
    for (const auto& d : diffs)
      spdlog::error("[ledger] catalog differs from the chart: {}", d);
    spdlog::error("[ledger] refusing to start: run the migrations (db/ledger/migrations) that match this build");
    return false;
  }

  r->ledger = std::make_unique<ledger::Ledger>(r->catalog, r->storage, ledger::LedgerOptions{ 10 });
  spdlog::info("[ledger] chart in sync with postgres 'ledger': {} account types, {} templates", r->catalog->accountTypes().size(),
               r->catalog->templates().size());
  runtime_ = std::move(r);
  return true;
}

void stop()
{
  runtime_.reset();
}

ledger::Ledger& engine()
{
  return *rt().ledger;
}

const ledger::Catalog& catalog()
{
  return *rt().catalog;
}

ledger::pg::PostgresStorage& storage()
{
  return *rt().storage;
}

ledger::Unit unitOf(ledger_api::Currency currency, std::optional<ledger_api::MoneyType> moneyType)
{
  return ledger::Unit{ static_cast<ledger::MoneyType>(ledger_api::toInt(moneyType.value_or(ledger_api::MoneyType::RealMoney))),
                       static_cast<ledger::Currency>(ledger_api::toInt(currency)) };
}

ledger::Unit chipsOf(ledger_api::Currency currency)
{
  return unitOf(currency, ledger_api::MoneyType::TournamentChips);
}

std::string providerRef(ledger_api::PaymentProvider provider)
{
  return ledger_api::toStringStd(provider);
}

std::shared_ptr<Account> accountOf(const ledger::AccountKey& key)
{
  const auto type  = enumOf<ledger_api::AccountType>(key.type);
  const auto money = enumOf<ledger_api::MoneyType>(key.unit.moneyType);
  if (!type || !money)
    return nullptr;
  const std::optional<ledger_api::Currency> currency =
    key.unit.currency == 0 ? std::nullopt : enumOf<ledger_api::Currency>(key.unit.currency);
  return AccountValidator::create(*type, key.owner, *money, currency, key.ref).model;
}

ledger::templates::Meta meta(ledger_api::UpdateBalanceReason reason, std::optional<std::string> actor, std::optional<std::string> comment)
{
  ledger::templates::Meta m;
  m.service = kServiceName;
  m.reason  = static_cast<ledger::ReasonCode>(ledger_api::toInt(reason));
  m.actor   = std::move(actor);
  m.comment = std::move(comment);
  return m;
}

boxpp::HttpResult<Receipt> answer(const ledger::PostOutcome& out)
{
  const std::string why = std::string(ledger::toString(out.result)) + (out.message.empty() ? "" : ": " + out.message);
  switch (out.result)
  {
    case ledger::PostResult::Posted:
      return boxpp::HttpResult<Receipt>(ReceiptValidator::create(ledger_api::PostingResult::Posted, out.entryId, balancesOf(out.balances)));
    case ledger::PostResult::AlreadyPosted:
      return boxpp::HttpResult<Receipt>(ReceiptValidator::create(ledger_api::PostingResult::AlreadyPosted, out.entryId, {}));
    case ledger::PostResult::NothingToPost:
      return boxpp::HttpResult<Receipt>(ReceiptValidator::create(ledger_api::PostingResult::NothingToPost, 0, {}));
    case ledger::PostResult::IdempotencyConflict:
      return boxpp::HttpResult<Receipt>(Code::Conflict, why);
    case ledger::PostResult::InsufficientFunds:
    case ledger::PostResult::AccountClosed:
    case ledger::PostResult::PreconditionFailed:
      return boxpp::HttpResult<Receipt>(Code::Unprocessable_Entity, why);
    case ledger::PostResult::Unavailable:
      return boxpp::HttpResult<Receipt>(Code::Service_Unavailable, why);
    case ledger::PostResult::Invalid:
      break;
  }
  return boxpp::HttpResult<Receipt>(Code::Bad_Request, why);
}

boxpp::HttpResult<Receipt> answer(const ledger::templates::Result<ledger::JournalEntrySpec>& spec)
{
  if (!spec.ok())
    return boxpp::HttpResult<Receipt>(Code::Bad_Request, spec.error);
  return answer(engine().post(*spec.value));
}

CasinoLegs casinoLegs(const std::vector<std::string>& callbackIds)
{
  CasinoLegs out;
  auto keyOf = [](ledger::AccountId id) -> std::optional<ledger::AccountKey>
  {
    const auto stored = storage().account(id);
    return stored ? std::optional<ledger::AccountKey>(stored->key) : std::nullopt;
  };
  for (const auto& id : callbackIds)
  {
    const auto entries = engine().entriesByLink(ledger::Link{ ledger::chart::link::AggregatorTx, id });
    // The callback's own entry is the one whose idempotency key is the callback (a rollback links
    // its targets too).
    const ledger::JournalEntryRecord* own = nullptr;
    for (const auto& e : entries)
    {
      if (e.idempotencyKey == "casino:" + id)
        own = &e;
    }
    if (!own)
    {
      out.missing = id;
      return out;
    }
    for (const auto& leg : ledger::templates::casino::legsOf(*own, keyOf))
      out.legs.push_back(leg);
  }
  return out;
}

std::string jsonObject(std::initializer_list<std::pair<const char*, std::string>> fields)
{
  std::string out = "{";
  for (const auto& [name, value] : fields)
  {
    if (out.size() > 1)
      out += ",";
    out += "\"" + std::string(name) + "\":\"";
    for (const char ch : value)
    {
      if (ch == '"' || ch == '\\')
        out += '\\';
      if (static_cast<unsigned char>(ch) >= 0x20)
        out += ch;
    }
    out += "\"";
  }
  return out + "}";
}

boxpp::RmqResult<EntryPosted> published(const ledger::PostOutcome& out, const std::string& idempotencyKey)
{
  switch (out.result)
  {
    case ledger::PostResult::Posted:
      return boxpp::RmqResult<EntryPosted>(EntryPostedValidator::create(out.entryId, ledger_api::PostingResult::Posted, idempotencyKey).model);
    case ledger::PostResult::AlreadyPosted:
      return boxpp::RmqResult<EntryPosted>(EntryPostedValidator::create(out.entryId, ledger_api::PostingResult::AlreadyPosted, idempotencyKey).model);
    case ledger::PostResult::Unavailable:
      return boxpp::RmqResult<EntryPosted>::makeRetry(std::string("Unavailable: ") + out.message);
    default:
      spdlog::error("[ledger] payment event {} refused: {} {}", idempotencyKey, ledger::toString(out.result), out.message);
      return boxpp::RmqResult<EntryPosted>::makeError(std::string(ledger::toString(out.result)) + ": " + out.message);
  }
}

} // namespace ledger_service
