#include "BillingService.hpp"

#include "billing/psps/Registry.hpp"
#include "billing/transport/HeaderTransport.hpp"
#include "generated/cpp/clients/AccountServiceApiPrivateClient.hpp"
#include "generated/cpp/clients/ExchangeRateApiApiClient.hpp"
#include "generated/cpp/clients/LedgerServiceAdminClient.hpp"
#include "generated/cpp/clients/LedgerServicePublicClient.hpp"
#include "generated/cpp/models/BillingHealthValidator.hpp"

#include <chrono>
#include <map>
#include <string>
#include <utility>

#include <boxpp/client/CurlTransport.hpp>
#include <boxpp/service/Failures.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <spdlog/spdlog.h>

// The service's members, its lifetime and how its endpoints answer a failure.
//
// The base (BillingServiceBase, over boxpp::BaseService) creates, wires and runs every resource the spec
// declares — the three HTTP servers, the `billing` PostgreSQL pool, the `events` RabbitMQ connection —
// and the chron scheduler. The members are built here, before start(): nothing in them touches a
// resource until a request or a job runs (the storage takes a connection of the `billing` pool per call),
// and the clients only keep their settings. onInit() runs once LAST, when every resource is up.

namespace
{

std::shared_ptr<billing_api::LedgerServiceAdminClient> ledgerAdmin(const BillingSettings& settings,
                                                                   const std::shared_ptr<boxpp::HttpTransport>& transport) noexcept
{
  return std::make_shared<billing_api::LedgerServiceAdminClient>(transport,
                                                                 billing_api::LedgerServiceAdminClient::JwtProvider{},
                                                                 settings.ledger().api_key(),
                                                                 std::string(settings.ledger().base_url().value()),
                                                                 settings.ledger().timeout());
}

std::shared_ptr<billing_api::LedgerServicePublicClient> ledgerReads(const BillingSettings& settings,
                                                                    const std::shared_ptr<boxpp::HttpTransport>& transport) noexcept
{
  // The ledger's public server has its own port and key.
  return std::make_shared<billing_api::LedgerServicePublicClient>(transport,
                                                                  billing_api::LedgerServicePublicClient::JwtProvider{},
                                                                  settings.ledger_public().api_key(),
                                                                  std::string(settings.ledger_public().base_url().value()),
                                                                  settings.ledger_public().timeout());
}

std::shared_ptr<billing_api::AccountServiceApiPrivateClient> accountService(const BillingSettings& settings,
                                                                            const std::shared_ptr<boxpp::HttpTransport>& transport) noexcept
{
  const auto authenticated = std::make_shared<billing::HeaderTransport>(transport,
                                                                        std::map<std::string, std::string>{
                                                                          {"X-Auth-Token", settings.account_service().api_key()},
                                                                        });
  return std::make_shared<billing_api::AccountServiceApiPrivateClient>(authenticated,
                                                                       billing_api::AccountServiceApiPrivateClient::JwtProvider{},
                                                                       "",
                                                                       std::string(settings.account_service().base_url().value()),
                                                                       settings.account_service().timeout());
}

std::shared_ptr<billing_api::ExchangeRateApiApiClient> exchangeRates(const BillingSettings& settings,
                                                                     const std::shared_ptr<boxpp::HttpTransport>& transport) noexcept
{
  return std::make_shared<billing_api::ExchangeRateApiApiClient>(transport,
                                                                 billing_api::ExchangeRateApiApiClient::JwtProvider{},
                                                                 "",
                                                                 settings.exchange_rate_api_url() ? std::string(settings.exchange_rate_api_url()->value())
                                                                                                  : std::string(),
                                                                 std::chrono::milliseconds(10000));
}

} // namespace

BillingService::BillingService(Settings::CPtr settings, BillingSettings billing) noexcept
  : BillingServiceBase(std::move(settings))
  , settings_(std::move(billing))
  , storage_(
      [this]() noexcept
      {
        return billingPostgres().acquireConnection();
      })
  , transport_(std::make_shared<boxpp::CurlTransport>())
  , ledger_(ledgerAdmin(settings_, transport_), ledgerReads(settings_, transport_))
  , players_(accountService(settings_, transport_))
  , exchange_(settings_, exchangeRates(settings_, transport_))
  , integrations_()
{
  integrations_ = billing::psps::allIntegrations(*this);
}

BillingService::~BillingService() noexcept = default;

const BillingSettings& BillingService::serviceSettings() const noexcept
{
  return settings_;
}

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

const std::shared_ptr<boxpp::HttpTransport>& BillingService::transport() const noexcept
{
  return transport_;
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
  spdlog::info("[billing] started: ledger at {}, account_service at {}",
               std::string(settings_.ledger().base_url().value()),
               std::string(settings_.account_service().base_url().value()));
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
