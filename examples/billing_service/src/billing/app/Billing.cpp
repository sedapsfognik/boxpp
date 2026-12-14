#include "billing/app/Billing.hpp"

#include "billing/providers/Registry.hpp"
#include "billing/transport/HeaderTransport.hpp"
#include "generated/cpp/clients/AccountServiceApiPrivateClient.hpp"
#include "generated/cpp/clients/ExchangeRateApiApiClient.hpp"
#include "generated/cpp/clients/LedgerServiceAdminClient.hpp"
#include "generated/cpp/clients/LedgerServicePublicClient.hpp"

#include <chrono>
#include <string>
#include <utility>

namespace billing
{

namespace
{

std::chrono::milliseconds timeoutOf(const ServiceEndpoint& endpoint) noexcept
{
  return std::chrono::milliseconds(endpoint.timeout_ms());
}

std::shared_ptr<billing_api::LedgerServiceAdminClient> ledgerAdmin(const BillingSettings& settings,
                                                                   const std::shared_ptr<boxpp::HttpTransport>& transport) noexcept
{
  return std::make_shared<billing_api::LedgerServiceAdminClient>(transport,
                                                                 billing_api::LedgerServiceAdminClient::JwtProvider{},
                                                                 settings.ledger().api_key(),
                                                                 std::string(settings.ledger().base_url().value()),
                                                                 timeoutOf(settings.ledger()));
}

std::shared_ptr<billing_api::LedgerServicePublicClient> ledgerReads(const BillingSettings& settings,
                                                                    const std::shared_ptr<boxpp::HttpTransport>& transport) noexcept
{
  // The ledger's public server has its own port and key.
  return std::make_shared<billing_api::LedgerServicePublicClient>(transport,
                                                                  billing_api::LedgerServicePublicClient::JwtProvider{},
                                                                  settings.ledger_public().api_key(),
                                                                  std::string(settings.ledger_public().base_url().value()),
                                                                  timeoutOf(settings.ledger_public()));
}

std::shared_ptr<billing_api::AccountServiceApiPrivateClient> accountService(const BillingSettings& settings,
                                                                            const std::shared_ptr<boxpp::HttpTransport>& transport) noexcept
{
  const auto authenticated = std::make_shared<HeaderTransport>(transport,
                                                               std::map<std::string, std::string>{
                                                                 {"X-Auth-Token", settings.account_service().api_key()},
                                                               });
  return std::make_shared<billing_api::AccountServiceApiPrivateClient>(authenticated,
                                                                       billing_api::AccountServiceApiPrivateClient::JwtProvider{},
                                                                       "",
                                                                       std::string(settings.account_service().base_url().value()),
                                                                       timeoutOf(settings.account_service()));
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

Billing::Billing(BillingSettings settings, BillingStorage::Lender lender, std::shared_ptr<boxpp::HttpTransport> transport) noexcept
  : settings_(std::move(settings))
  , storage_(std::move(lender))
  , transport_(std::move(transport))
  , ledger_(ledgerAdmin(settings_, transport_), ledgerReads(settings_, transport_))
  , players_(accountService(settings_, transport_))
  , exchange_(settings_, exchangeRates(settings_, transport_))
  , integrations_()
{
  integrations_ = providers::allIntegrations(*this);
}

Billing::~Billing() noexcept = default;

const BillingSettings& Billing::settings() const noexcept
{
  return settings_;
}

const BillingStorage& Billing::storage() const noexcept
{
  return storage_;
}

const ledger::LedgerPort& Billing::ledger() const noexcept
{
  return ledger_;
}

const PlayerDirectory& Billing::players() const noexcept
{
  return players_;
}

money::Exchange& Billing::exchange() noexcept
{
  return exchange_;
}

const std::shared_ptr<boxpp::HttpTransport>& Billing::transport() const noexcept
{
  return transport_;
}

ProviderIntegration* Billing::integration(billing_api::PspId provider) const noexcept
{
  const auto found = integrations_.find(provider);
  return found == integrations_.end() ? nullptr : found->second.get();
}

} // namespace billing
