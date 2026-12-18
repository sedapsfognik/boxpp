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
  , ledgerAdmin_(clientTransport(), settings.ledgerAdmin())
  , ledgerPublic_(clientTransport(), settings.ledgerPublic())
  , accountService_(clientTransport(), settings.accountService())
  , exchangeRates_(clientTransport(), settings.exchangeRates())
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
  , exchange_(settings, exchangeRates_, settings.exchangeRates())
  , integrations_()
{
  integrations_ = billing::psps::getAllIntegrations(*this);
}

BillingService::~BillingService() noexcept = default;

const billing::BillingStorage& BillingService::getStorage() const noexcept
{
  return storage_;
}

const billing_api::LedgerServicePublicClient& BillingService::getLedgerPublic() const noexcept
{
  return ledgerPublic_;
}

const billing_api::AccountServiceApiPrivateClient& BillingService::getAccountService() const noexcept
{
  return accountService_;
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
  spdlog::info("[billing] started: ledger at {}, account_service at {}", getSettings().ledgerAdmin().baseUrl(), getSettings().accountService().baseUrl());
  return true;
}

void BillingService::onShutdown() noexcept
{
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
