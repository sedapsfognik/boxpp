#include "src/Ledger.hpp"

#include "ledger/core/errors.h"
#include "ledger/templates/chart.h"

#include <spdlog/spdlog.h>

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

constexpr ledger::MoneyType kRealMoney = 1;

std::string currencyName(ledger::Unit unit)
{
  if (unit.moneyType == kRealMoney)
  {
    switch (unit.currency)
    {
      case 978:
        return "EUR";
      case 840:
        return "USD";
      case 826:
        return "GBP";
    }
  }
  if (unit.moneyType == ledger::chart::kWagerMoneyType)
    return "WAGER-" + currencyName(ledger::Unit{ kRealMoney, unit.currency });
  return unit.toString();
}

std::vector<AccountBalance> balancesOf(const std::map<ledger::AccountKey, ledger::Amount>& touched)
{
  std::vector<AccountBalance> out;
  for (const auto& [key, balance] : touched)
  {
    const auto account = engine().account(key);
    auto made          = AccountBalanceValidator::create(accountLabel(key), accountTypeCode(key.type), balance, account ? account->open : true);
    if (made.model)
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

ledger::Unit unitOf(ledger_api::Currency currency)
{
  switch (currency)
  {
    case ledger_api::Currency::EUR:
      return ledger::Unit{ kRealMoney, 978 };
    case ledger_api::Currency::USD:
      return ledger::Unit{ kRealMoney, 840 };
    case ledger_api::Currency::GBP:
      return ledger::Unit{ kRealMoney, 826 };
  }
  return ledger::Unit{ kRealMoney, 0 };
}

std::string accountTypeCode(ledger::AccountTypeId type)
{
  const auto* def = catalog().accountType(type);
  return def ? def->code : "type_" + std::to_string(type);
}

std::string accountLabel(const ledger::AccountKey& key)
{
  std::string label = accountTypeCode(key.type) + "/" + std::to_string(key.owner) + "/" + currencyName(key.unit);
  if (!key.ref.empty())
    label += "/" + key.ref;
  return label;
}

ledger::templates::Meta meta(ledger::ReasonCode reason, std::optional<std::string> actor, std::optional<std::string> comment)
{
  ledger::templates::Meta m;
  m.service = kServiceName;
  m.reason  = reason;
  m.actor   = std::move(actor);
  m.comment = std::move(comment);
  return m;
}

boxpp::HttpResult<Receipt> answer(const std::function<ledger::PostOutcome()>& post)
{
  try
  {
    const ledger::PostOutcome out = post();
    const std::string why         = std::string(ledger::toString(out.result)) + (out.message.empty() ? "" : ": " + out.message);
    switch (out.result)
    {
      case ledger::PostResult::Posted:
        return boxpp::HttpResult<Receipt>(ReceiptValidator::create("posted", out.entryId, balancesOf(out.balances)));
      case ledger::PostResult::AlreadyPosted:
        return boxpp::HttpResult<Receipt>(ReceiptValidator::create("already_posted", out.entryId, {}));
      case ledger::PostResult::IdempotencyConflict:
        return boxpp::HttpResult<Receipt>(Code::Conflict, why);
      case ledger::PostResult::InsufficientFunds:
      case ledger::PostResult::AccountClosed:
      case ledger::PostResult::PreconditionFailed:
        return boxpp::HttpResult<Receipt>(Code::Unprocessable_Entity, why);
      case ledger::PostResult::Invalid:
        break;
    }
    return boxpp::HttpResult<Receipt>(Code::Bad_Request, why);
  }
  catch (const ledger::RetryableError& e)
  {
    return boxpp::HttpResult<Receipt>(Code::Service_Unavailable, std::string("the ledger is busy, retry: ") + e.what());
  }
  catch (const std::exception& e)
  {
    spdlog::error("[ledger] posting failed: {}", e.what());
    return boxpp::HttpResult<Receipt>(Code::Service_Unavailable, "the ledger's database failed");
  }
}

boxpp::RmqResult<EntryPosted> published(const std::function<ledger::PostOutcome()>& post, const std::string& idempotencyKey)
{
  try
  {
    const ledger::PostOutcome out = post();
    if (out.result == ledger::PostResult::Posted || out.result == ledger::PostResult::AlreadyPosted)
    {
      const char* what = out.result == ledger::PostResult::Posted ? "posted" : "already_posted";
      return boxpp::RmqResult<EntryPosted>(EntryPostedValidator::create(out.entryId, what, idempotencyKey).model);
    }
    spdlog::error("[ledger] payment event {} refused: {} {}", idempotencyKey, ledger::toString(out.result), out.message);
    return boxpp::RmqResult<EntryPosted>::makeError(std::string(ledger::toString(out.result)) + ": " + out.message);
  }
  catch (const std::exception& e)
  {
    spdlog::error("[ledger] payment event {} failed: {}", idempotencyKey, e.what());
    return boxpp::RmqResult<EntryPosted>::makeError(e.what());
  }
}

} // namespace ledger_service
