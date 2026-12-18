#include "service/BillingService.hpp"

#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/BillingHealthValidator.hpp"
#include "generated/cpp/models/PspRefValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/transactions/PaymentGroups.hpp"
#include "psps/Registry.hpp"
#include "storage/BillingDatabase.hpp"

#include <map>
#include <string>
#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <spdlog/spdlog.h>

// The service's members, its lifetime and how its endpoints answer a failure.
//
// The base (BillingServiceBase, over boxpp::BaseService) creates, wires and runs every resource the spec
// declares — the three HTTP servers, the `billing` PostgreSQL pool, the `events` RabbitMQ connection —
// the HTTP transport every client shares and the chron scheduler (which runs boxpp's outbox retry job
// too). The members are built here (the clients of the services billing calls first, from their
// ClientSettings in BillingSettings; then the outbox that delivers billing's at-least-once calls), from
// the settings main() validated, before start(): nothing in them touches a resource until a request or a
// job runs (the storage takes a connection of the `billing` pool per call). onInit() runs once every
// resource is connected, before anything is served.

BillingService::BillingService(const BillingSettings& settings) noexcept
  : BillingServiceBase(settings)
  , ledgerAdmin_(clientTransport(), settings.ledger_admin())
  , ledgerPublic_(clientTransport(), settings.ledger_public())
  , accountService_(clientTransport(), settings.account_service())
  , exchangeRates_(clientTransport(), settings.exchange_rates())
  , ledgerVerdicts_()
  , ledgerAdminSender_(ledgerAdmin_, ledgerVerdicts_)
  , outbox_(*this,
            std::string(billing::billingDatabase),
            [this]() noexcept
            {
              return getBillingPostgres().acquireConnection();
            },
            settings.outbox(),
            {&ledgerAdminSender_})
  , storage_(
      [this]() noexcept
      {
        return getBillingPostgres().acquireConnection();
      },
      outbox_,
      ledgerAdmin_,
      [this]() noexcept -> boxpp::RmqClient&
      {
        return getEventsRmq();
      })
  , ledger_(ledgerPublic_)
  , players_(accountService_)
  , exchange_(settings, exchangeRates_, settings.exchange_rates())
  , integrations_()
{
  integrations_ = billing::psps::getAllIntegrations(*this);
}

BillingService::~BillingService() noexcept = default;

const billing::BillingStorage& BillingService::getStorage() const noexcept
{
  return storage_;
}

const billing::ledger::LedgerPort& BillingService::getLedger() const noexcept
{
  return ledger_;
}

const billing::PlayerDirectory& BillingService::getPlayers() const noexcept
{
  return players_;
}

billing::money::Exchange& BillingService::getExchange() noexcept
{
  return exchange_;
}

billing::PspIntegration* BillingService::getIntegration(const billing_api::PspId psp) const noexcept
{
  return billing::PspIntegration::find(integrations_, psp);
}

bool BillingService::onInit() noexcept
{
  spdlog::info("[billing] started: ledger at {}, account_service at {}", getSettings().ledger_admin().base_url(), getSettings().account_service().base_url());
  return true;
}

void BillingService::onShutdown() noexcept
{
}

boxpp::ServiceError BillingService::as400Or503(const boxpp::ServiceError& failure) noexcept
{
  switch (failure.type())
  {
    case boxpp::ServiceErrorType::BadRequest:
    case boxpp::ServiceErrorType::NotFound:
    case boxpp::ServiceErrorType::Conflict:
    case boxpp::ServiceErrorType::BadGateway:
      return boxpp::serviceError(boxpp::ServiceErrorType::BadRequest, failure.message(), failure.code());
    case boxpp::ServiceErrorType::Unavailable:
    case boxpp::ServiceErrorType::Internal:
      return boxpp::serviceError(boxpp::ServiceErrorType::Unavailable, failure.message(), failure.code());
  }

  return boxpp::serviceError(boxpp::ServiceErrorType::Unavailable, failure.message(), failure.code());
}

boxpp::ServiceError BillingService::as400Or502Or503(const boxpp::ServiceError& failure) noexcept
{
  return failure.type() == boxpp::ServiceErrorType::BadGateway ? failure : as400Or503(failure);
}

boxpp::ServiceError BillingService::as404Or503(const boxpp::ServiceError& failure) noexcept
{
  return failure.type() == boxpp::ServiceErrorType::NotFound ? failure : as503(failure);
}

boxpp::ServiceError BillingService::as503(const boxpp::ServiceError& failure) noexcept
{
  return boxpp::serviceError(boxpp::ServiceErrorType::Unavailable, failure.message(), failure.code());
}

boxpp::ServiceError BillingService::as400(const boxpp::ServiceError& failure) noexcept
{
  return boxpp::serviceError(boxpp::ServiceErrorType::BadRequest, failure.message(), failure.code());
}

boxpp::ServiceResult<void> BillingService::answered(const std::optional<boxpp::ServiceError>& failed, const Fold fold) noexcept
{
  if (failed)
  {
    return boxpp::ServiceResult<void>::ofError(fold(*failed));
  }

  return boxpp::ServiceResult<void>::of();
}

PspRef BillingService::getPspRef(const billing_api::PspId id) noexcept
{
  return billing::expectValid(PspRefValidator::create({.id = id}), "PspRef");
}

void BillingService::logDroppedStatuses(const TransactionSearch& search) noexcept
{
  std::string dropped;
  for (const billing_api::TransactionType type : billing::transactions::getDroppedStatuses(search.statuses()))
  {
    dropped += billing_api::toStringStd(type) + " ";
  }

  if (!dropped.empty())
  {
    spdlog::warn("[billing] unknown transaction statuses, skipping: {}", dropped);
  }
}

const billing::PspIntegrations& BillingService::getIntegrations() const noexcept
{
  return integrations_;
}
