#include "glue/LedgerLifetime.hpp"

#include "generated/cpp/models/core/LedgerOptionsValidator.hpp"
#include "generated/cpp/models/settings/LedgerSettings.hpp"
#include "generated/cpp/types/ServiceName.hpp"
#include "glue/RunningLedger.hpp"
#include "glue/StorageFailureText.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/StorageResultAccess.hpp"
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

namespace ledger_service
{

namespace
{

// Set by startLedger(), reset by stopLedger().
std::unique_ptr<RunningLedger> running;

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

// Before startLedger(): a ledger with nothing to run on refuses everything, as values (so it never
// gets to retry).
ledger::Ledger& inertLedger() noexcept
{
  static ledger::Ledger ledger{nullptr, nullptr, ledgerOptions(0)};
  return ledger;
}

// A connection borrowed from boxpp's pool for the `ledger` database, for one storage transaction
// (or read): the guard it holds returns the connection when the storage drops the lease. A pool
// that isn't connected lends nothing: a Lease without a connection, which the storage answers as
// Failed.
ledger::pg::Lease leaseConnection(LedgerService& service) noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = service.ledgerPostgres().acquireConnection();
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

// The same from the `ledger_replica` database's pool.
ledger::pg::Lease leaseReplicaConnection(LedgerService& service) noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = service.ledgerReplicaPostgres().acquireConnection();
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
bool chartIsValid(const std::shared_ptr<ledger::Catalog>& catalog) noexcept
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

// Whether the database's catalog tables hold what the chart says, every difference logged.
bool databaseMatchesChart(ledger::StorageReader& storage, const ledger::Catalog& catalog) noexcept
{
  const ledger::StorageResult<std::vector<std::string>> verified = storage.verifyCatalog(catalog);
  const std::vector<std::string>* const differences              = ledger::valueOf(verified);
  if (!differences)
  {
    spdlog::error("[ledger] can't read the catalog tables of postgres 'ledger': {}", storageFailureText(ledger::failureOf(verified)));
    return false;
  }
  if (differences->empty())
  {
    return true;
  }
  for (const std::string& difference : *differences)
  {
    spdlog::error("[ledger] catalog differs from the chart: {}", difference);
  }
  spdlog::error("[ledger] refusing to start: run the migrations (db/ledger/migrations) that match this build");
  return false;
}

} // namespace

bool startLedger(LedgerService& service) noexcept
{
  const LedgerSettings& settings                 = service.serviceSettings();
  const std::shared_ptr<ledger::Catalog> catalog = ledger::chart::standardCatalog();
  if (!chartIsValid(catalog))
  {
    return false;
  }
  const auto storage = std::make_shared<ledger::pg::PostgresStorage>(
    [&service]() noexcept
    {
      return leaseConnection(service);
    },
    settings.db_lock_timeout());
  if (!databaseMatchesChart(*storage, *catalog))
  {
    return false;
  }
  const auto replica = std::make_shared<ledger::pg::PostgresStorage>(
    [&service]() noexcept
    {
      return leaseReplicaConnection(service);
    },
    settings.db_lock_timeout());
  running = std::make_unique<RunningLedger>(RunningLedger{
    .catalog = catalog,
    .storage = storage,
    .replica = replica,
    .ledger  = std::make_unique<ledger::Ledger>(catalog, storage, ledgerOptions(settings.max_retries())),
  });
  spdlog::info("[ledger] chart in sync with postgres 'ledger': {} account types, {} operations", catalog->accountTypes().size(), catalog->operations().size());
  return true;
}

void stopLedger() noexcept
{
  running.reset();
}

ledger::Ledger& engine() noexcept
{
  return running ? *running->ledger : inertLedger();
}

const RunningLedger* runningLedger() noexcept
{
  return running.get();
}

} // namespace ledger_service
