#include "BillingService.hpp"

#include "billing/psps/Registry.hpp"
#include "generated/cpp/models/BillingHealthValidator.hpp"

#include <map>
#include <string>
#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <spdlog/spdlog.h>

// The service's members, its lifetime and how its endpoints answer a failure.
//
// The base (BillingServiceBase, over boxpp::BaseService) creates, wires and runs every resource the spec
// declares — the three HTTP servers, the `billing` PostgreSQL pool, the `events` RabbitMQ connection —
// the HTTP transport every client shares and the chron scheduler. The members are built here (the clients
// of the services billing calls first, from their ClientSettings in BillingSettings), from
// the settings main() validated, before start(): nothing in them touches a resource until a request or a
// job runs (the storage takes a connection of the `billing` pool per call). onInit() runs once every
// resource is connected, before anything is served.

BillingService::BillingService(const ValidSettings& settings) noexcept
  : BillingServiceBase(settings)
  , ledgerAdmin_(clientTransport(), serviceSettings().ledger_admin())
  , ledgerPublic_(clientTransport(), serviceSettings().ledger_public())
  , accountService_(clientTransport(), serviceSettings().account_service())
  , exchangeRates_(clientTransport(), serviceSettings().exchange_rates())
  , storage_(
      [this]() noexcept
      {
        return billingPostgres().acquireConnection();
      })
  , ledger_(ledgerAdmin_, ledgerPublic_)
  , players_(accountService_)
  , exchange_(serviceSettings(), exchangeRates_, serviceSettings().exchange_rates())
  , integrations_()
{
  integrations_ = billing::psps::allIntegrations(*this);
}

BillingService::~BillingService() noexcept = default;

const billing::BillingStorage& BillingService::storage() const noexcept
{
  return storage_;
}

const billing::ledger::LedgerPort& BillingService::ledger() const noexcept
{
  return ledger_;
}

const billing::PlayerDirectory& BillingService::players() const noexcept
{
  return players_;
}

billing::money::Exchange& BillingService::exchange() noexcept
{
  return exchange_;
}

billing::PspIntegration* BillingService::integration(const billing_api::PspId psp) const noexcept
{
  const auto found = integrations_.find(psp);
  return found == integrations_.end() ? nullptr : found->second.get();
}

boxpp::Outcome<BillingHealth> BillingService::health() noexcept
{
  return boxpp::Outcome<BillingHealth>::of(BillingHealthValidator::create(std::string("ok")));
}

bool BillingService::onInit() noexcept
{
  spdlog::info(
    "[billing] started: ledger at {}, account_service at {}", serviceSettings().ledger_admin().base_url(), serviceSettings().account_service().base_url());
  return true;
}

void BillingService::onShutdown() noexcept
{
}

boxpp::Failure BillingService::as400Or503(const boxpp::Failure& failure) noexcept
{
  switch (failure.kind())
  {
    case boxpp::FailureKind::BadRequest:
    case boxpp::FailureKind::NotFound:
    case boxpp::FailureKind::Conflict:
    case boxpp::FailureKind::BadGateway:
      return boxpp::failure(boxpp::FailureKind::BadRequest, failure.message(), failure.code());
    case boxpp::FailureKind::Unavailable:
    case boxpp::FailureKind::Internal:
      return boxpp::failure(boxpp::FailureKind::Unavailable, failure.message(), failure.code());
  }
  return boxpp::failure(boxpp::FailureKind::Unavailable, failure.message(), failure.code());
}

boxpp::Failure BillingService::as400Or502Or503(const boxpp::Failure& failure) noexcept
{
  return failure.kind() == boxpp::FailureKind::BadGateway ? failure : as400Or503(failure);
}

boxpp::Failure BillingService::as404Or503(const boxpp::Failure& failure) noexcept
{
  return failure.kind() == boxpp::FailureKind::NotFound ? failure : as503(failure);
}

boxpp::Failure BillingService::as503(const boxpp::Failure& failure) noexcept
{
  return boxpp::failure(boxpp::FailureKind::Unavailable, failure.message(), failure.code());
}

boxpp::Failure BillingService::as400(const boxpp::Failure& failure) noexcept
{
  return boxpp::failure(boxpp::FailureKind::BadRequest, failure.message(), failure.code());
}

boxpp::Outcome<void> BillingService::answered(const std::optional<boxpp::Failure>& failed, const Fold fold) noexcept
{
  if (failed)
  {
    return boxpp::Outcome<void>::fail(fold(*failed));
  }
  return boxpp::Outcome<void>::of();
}
