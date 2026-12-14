#include "src/glue/BillingLifetime.hpp"

#include "generated/cpp/service/BillingService/BillingService.hpp"

#include <memory>
#include <optional>
#include <utility>

#include <boxpp/Fatal.hpp>
#include <boxpp/client/CurlTransport.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <spdlog/spdlog.h>

namespace billing_service
{

namespace
{

// Set by configure(), consumed by startBilling().
std::optional<BillingSettings> configured;
// Set by startBilling(), reset by stopBilling().
std::unique_ptr<billing::Billing> running;

} // namespace

void configure(const BillingSettings& settings) noexcept
{
  configured = settings;
}

bool startBilling(BillingService& service) noexcept
{
  if (!configured)
  {
    spdlog::error("[billing] no billing settings (config/billing.json)");
    return false;
  }
  BillingService* const owner = &service;
  running                     = std::make_unique<billing::Billing>(
    *configured,
    [owner]() noexcept
    {
      return owner->billingPostgres().acquireConnection();
    },
    std::make_shared<boxpp::CurlTransport>());
  spdlog::info("[billing] started: ledger at {}, account_service at {}",
               std::string(configured->ledger().base_url().value()),
               std::string(configured->account_service().base_url().value()));
  return true;
}

void stopBilling() noexcept
{
  running.reset();
}

billing::Billing& app() noexcept
{
  if (!running)
  {
    boxpp::fatal("billing is used before it started");
  }
  return *running;
}

} // namespace billing_service
