#include "LedgerService.hpp"

#include "generated/cpp/enums/PostingResult.hpp"
#include "generated/cpp/enums/PostingResultConversions.hpp"
#include "generated/cpp/enums/StorageFault.hpp"
#include "generated/cpp/enums/StorageFaultConversions.hpp"
#include "generated/cpp/models/HealthResponseValidator.hpp"
#include "generated/cpp/models/ReceiptValidator.hpp"
#include "generated/cpp/models/core/LedgerOptionsValidator.hpp"
#include "generated/cpp/models/core/PostingOutcomeValidator.hpp"
#include "generated/cpp/models/settings/LedgerSettings.hpp"
#include "generated/cpp/types/ServiceName.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/core/TextForPeople.hpp"
#include "ledger/engine/StorageReader.hpp"
#include "ledger/operations/chart/StandardCatalog.hpp"
#include "ledger/storage/PostgresStorage.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <spdlog/spdlog.h>

// The service's lifetime, its health and how a posting becomes a Receipt.
//
// The base (LedgerServiceBase, over boxpp::BaseService) creates, wires and runs every resource the
// spec declares — the two HTTP servers, the `ledger` and `ledger_replica` PostgreSQL pools, the
// `payments` RabbitMQ connection — plus the chron scheduler. onInit() runs LAST, when the pools are
// up and the settings read, and builds the engine over them; until it has (the servers already
// serve), and once onShutdown() ran, the ledger refuses everything as values.

namespace
{

// How the engine runs here: "ledger_service" on every journal entry it posts, and a database that
// stays busy retried `maxRetries` times (LedgerSettings).
LedgerOptions ledgerOptions(const std::uint32_t maxRetries) noexcept
{
  const std::optional<ledger_api::ServiceName> service = ledger_api::ServiceName::create("ledger_service").value;
  if (!service)
  {
    boxpp::fatal("ledger_service is not a ServiceName");
  }
  return ledger::expectValid(LedgerOptionsValidator::create({
                               .service     = *service,
                               .max_retries = maxRetries,
                             }),
                             "the ledger's options");
}

// A connection borrowed from a boxpp pool, for one storage transaction (or read): the guard it holds
// returns the connection when the storage drops the lease. A pool that isn't connected lends
// nothing: a Lease without a connection, which the storage answers as Failed.
ledger::pg::Lease leaseConnection(boxpp::PostgresClient& database) noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = database.acquireConnection();
  if (!guard)
  {
    return ledger::pg::Lease{};
  }
  const auto held                           = std::make_shared<boxpp::PostgresConnectionGuard>(std::move(*guard));
  sqlpp::postgresql::connection& connection = **held;
  return ledger::pg::Lease{
    .connection = &connection,
    .poolGuard  = held,
  };
}

// The chart's errors, logged; true when there are none.
bool chartIsValid(const ledger::Catalog* catalog) noexcept
{
  if (!catalog)
  {
    spdlog::error("[ledger] no chart");
    return false;
  }
  for (const std::string& error : catalog->errors())
  {
    spdlog::error("[ledger] chart error: {}", error);
  }
  return catalog->ok();
}

} // namespace

LedgerService::LedgerService(Settings::CPtr settings) noexcept
  : LedgerServiceBase(std::move(settings))
  , catalog_(ledger::chart::standardCatalog())
  , inertLedger_(nullptr, nullptr, ledgerOptions(0))
{
}

Receipt LedgerService::emptyItemAnswer() noexcept
{
  return refusedReceipt(ledger::PostingResult::Invalid, "an empty item");
}

boxpp::Outcome<HealthResponse> LedgerService::health() noexcept
{
  return boxpp::Outcome<HealthResponse>::of(HealthResponseValidator::create()); // status is the spec's const: always "ok"
}

bool LedgerService::onInit() noexcept
{
  if (!chartIsValid(catalog_.get()))
  {
    return false;
  }
  const LedgerSettings& settings = serviceSettings();
  const auto storage             = std::make_shared<ledger::pg::PostgresStorage>(
    [this]() noexcept
    {
      return leaseConnection(ledgerPostgres());
    },
    settings.db_lock_timeout());
  const ledger::StorageResult<std::vector<std::string>> verified = storage->verifyCatalog(*catalog_);
  const std::vector<std::string>* const differences              = ledger::valueOf(verified);
  if (!differences)
  {
    spdlog::error("[ledger] can't read the catalog tables of postgres 'ledger': {}", storageFailureText(ledger::failureOf(verified)));
    return false;
  }
  if (!differences->empty())
  {
    for (const std::string& difference : *differences)
    {
      spdlog::error("[ledger] catalog differs from the chart: {}", difference);
    }
    spdlog::error("[ledger] refusing to start: run the migrations (db/ledger/migrations) that match this build");
    return false;
  }
  storage_ = storage;
  replica_ = std::make_shared<ledger::pg::PostgresStorage>(
    [this]() noexcept
    {
      return leaseConnection(ledgerReplicaPostgres());
    },
    settings.db_lock_timeout());
  ledger_ = std::make_unique<ledger::Ledger>(catalog_, storage_, ledgerOptions(settings.max_retries()));
  started_.store(true, std::memory_order_release);
  spdlog::info(
    "[ledger] chart in sync with postgres 'ledger': {} account types, {} operations", catalog_->accountTypes().size(), catalog_->operations().size());
  return true;
}

void LedgerService::onShutdown() noexcept
{
  // The engine stays alive until the service is destroyed (a request still running may be using
  // it); from now on engine() answers the inert ledger.
  started_.store(false, std::memory_order_release);
}

ledger::Ledger& LedgerService::engine() noexcept
{
  return started_.load(std::memory_order_acquire) && ledger_ ? *ledger_ : inertLedger_;
}

ledger::ReadResult<std::optional<AccountData>> LedgerService::storedAccount(const ledger::AccountId& id) noexcept
{
  return started_.load(std::memory_order_acquire) && storage_
           ? storage_->account(id)
           : ledger::ReadResult<std::optional<AccountData>>::fail(ledger::StorageFault::Failed, "the ledger is not started");
}

Receipt LedgerService::receiptOfPosting(const ledger::Result<ledger::JournalEntrySpec>& spec) noexcept
{
  return receiptOf(engine().post(spec));
}

Receipt LedgerService::receiptOf(const PostingOutcome& outcome) noexcept
{
  return outcome.result() == ledger::PostingResult::RetryTransaction ? refusedReceipt(ledger::PostingResult::Unavailable, refusalText(outcome))
                                                                     : PostingOutcomeValidator::toReceipt(outcome);
}

Receipt LedgerService::refusedReceipt(const ledger::PostingResult result, const std::string& why) noexcept
{
  return ledger::expectValid(ReceiptValidator::create({
                               .result = result,
                               .error  = ledger::asRefusal(why.empty() ? ledger_api::toStringStd(result) : why),
                             }),
                             "a refused item's Receipt");
}

std::string LedgerService::refusalText(const PostingOutcome& outcome) noexcept
{
  return outcome.error() ? outcome.error()->value() : std::string();
}

std::string LedgerService::storageFailureText(const StorageFailure& failure) noexcept
{
  return ledger_api::toStringStd(failure.fault()) + ": " + failure.message().value();
}
