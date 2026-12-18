#include "service/LedgerService.hpp"

#include "enums/StorageErrorType.hpp"
#include "enums/StorageErrorTypeConversions.hpp"
#include "generated/cpp/enums/PostingResult.hpp"
#include "generated/cpp/enums/PostingResultConversions.hpp"
#include "generated/cpp/models/HealthResponseValidator.hpp"
#include "generated/cpp/models/ReceiptValidator.hpp"
#include "generated/cpp/models/core/LedgerOptionsValidator.hpp"
#include "generated/cpp/models/core/PostingOutcomeValidator.hpp"
#include "generated/cpp/models/rmq/EntryPostedValidator.hpp"
#include "generated/cpp/models/settings/LedgerSettings.hpp"
#include "generated/cpp/types/IdempotencyKey.hpp"
#include "generated/cpp/types/ServiceName.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/TextForPeople.hpp"
#include "logic/operations/chart/StandardCatalog.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "storage/PostgresStorage.hpp"
#include "storage/engine/StorageReader.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <spdlog/spdlog.h>

// The service's lifetime, its health and how a posting becomes a Receipt.
//
// The base (LedgerServiceBase, over boxpp::BaseService) creates, wires and runs every resource the
// spec declares — the two HTTP servers, the `ledger` and `ledger_replica` PostgreSQL pools, the
// `payments` RabbitMQ connection — plus the chron scheduler. The constructor builds the ledger from
// the settings main() validated: the chart, the storages over the two pools (a connection is
// borrowed per transaction, once start() connected them) and the engine. onInit() runs when the pools
// are up and before anything is served: it checks the chart against the database and refuses to start
// when they differ.

namespace
{

// How the engine runs here: "ledger_service" on every journal entry it posts, and a database that
// stays busy retried `maxRetries` times (LedgerSettings).
LedgerOptions getLedgerOptions(const std::uint32_t maxRetries) noexcept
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

// The chart's errors, logged; true when there are none.
bool chartIsValid(const ledger::Catalog* catalog) noexcept
{
  if (!catalog)
  {
    spdlog::error("[ledger] no chart");
    return false;
  }

  for (const std::string& error : catalog->getErrors())
  {
    spdlog::error("[ledger] chart error: {}", error);
  }

  return catalog->ok();
}

} // namespace

LedgerService::LedgerService(const LedgerSettings& settings) noexcept
  : LedgerServiceBase(settings)
  , catalog_(ledger::chart::getStandardCatalog())
  , storage_(std::make_shared<ledger::pg::PostgresStorage>(
      [this]() noexcept
      {
        return getLedgerPostgres().acquireConnection();
      },
      settings.db_lock_timeout()))
  , replica_(std::make_shared<ledger::pg::PostgresStorage>(
      [this]() noexcept
      {
        return getLedgerReplicaPostgres().acquireConnection();
      },
      settings.db_lock_timeout()))
  , ledger_(catalog_, storage_, getLedgerOptions(settings.max_retries()))
{
}

Receipt LedgerService::emptyItemAnswer() noexcept
{
  return refusedReceipt(ledger::PostingResult::Invalid, "an empty item");
}

bool LedgerService::onInit() noexcept
{
  if (!chartIsValid(catalog_.get()))
  {
    return false;
  }

  const boxpp::StorageResult<std::vector<std::string>> verified = storage_->verifyCatalog(*catalog_);
  const std::vector<std::string>* const differences             = boxpp::valueOf(verified);
  if (!differences)
  {
    spdlog::error("[ledger] can't read the catalog tables of postgres 'ledger': {}", getStorageErrorText(boxpp::errorOf(verified)));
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

  spdlog::info(
    "[ledger] chart in sync with postgres 'ledger': {} account types, {} operations", catalog_->getAccountTypes().size(), catalog_->getOperations().size());
  return true;
}

void LedgerService::onShutdown() noexcept
{
}

ledger::Ledger& LedgerService::getEngine() noexcept
{
  return ledger_;
}

boxpp::StorageResult<std::optional<AccountData>> LedgerService::getStoredAccount(const ledger::AccountId& id) noexcept
{
  return storage_->getAccount(id);
}

Receipt LedgerService::getReceiptOfPosting(const ledger::Result<ledger::JournalEntrySpec>& spec) noexcept
{
  return getReceipt(getEngine().post(spec));
}

Receipt LedgerService::getReceipt(const PostingOutcome& outcome) noexcept
{
  return outcome.result() == ledger::PostingResult::RetryTransaction ? refusedReceipt(ledger::PostingResult::Unavailable, getRefusalText(outcome))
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

std::string LedgerService::getRefusalText(const PostingOutcome& outcome) noexcept
{
  return outcome.error() ? outcome.error()->value() : std::string();
}

std::string LedgerService::getStorageErrorText(const boxpp::StorageError& failure) noexcept
{
  return boxpp::toStringStd(failure.type()) + ": " + failure.message();
}

boxpp::ServiceResult<EntryPosted> LedgerService::getEntryPosted(const PostingOutcome& outcome, const std::string& getIdempotencyKey) noexcept
{
  const std::string why = ledger_api::toStringStd(outcome.result()) + ": " + getRefusalText(outcome);
  switch (outcome.result())
  {
    case ledger_api::PostingResult::Posted:
    case ledger_api::PostingResult::AlreadyPosted:
    {
      const std::optional<ledger_api::IdempotencyKey> key = ledger_api::IdempotencyKey::create(idempotencyKey).value;
      if (!key)
      {
        return boxpp::ServiceResult<EntryPosted>::ofError(boxpp::internal("idempotency key refused: " + why));
      }

      return boxpp::ServiceResult<EntryPosted>::of(EntryPostedValidator::create({
        .journal_entry_id = outcome.journal_entry_id(),
        .result           = outcome.result(),
        .idempotency_key  = *key,
      }));
    }
    case ledger_api::PostingResult::Unavailable:
    case ledger_api::PostingResult::RetryTransaction:
      return boxpp::ServiceResult<EntryPosted>::ofError(boxpp::unavailable(why));
    default:
      spdlog::error("[ledger] payment event {} refused: {}", idempotencyKey, why);
      return boxpp::ServiceResult<EntryPosted>::ofError(boxpp::conflict(why));
  }
}

// A stored row the API can't show, logged; the words of the answer.
std::string LedgerService::logCorrupt(const std::string& what) noexcept
{
  spdlog::error("[ledger] {}", what);
  return what;
}
