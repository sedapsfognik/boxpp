#pragma once

#include "billing/ledger/LedgerPort.hpp"
#include "billing/money/Exchange.hpp"
#include "billing/players/PlayerDirectory.hpp"
#include "billing/providers/ProviderIntegration.hpp"
#include "billing/storage/BillingStorage.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"

#include <map>
#include <memory>

#include <boxpp/client/HttpTransport.hpp>

namespace billing
{

/// Everything a handler, a flow or a provider works with: billing's settings, its database, the ledger,
/// account_service, the exchange rates, the HTTP transport every client shares (one pool of kept-alive
/// connections) and the providers by their PspId. Built once at start (src/Lifecycle.cpp) and
/// reached through billing_service::app().
class Billing
{
public:
  Billing(BillingSettings settings, BillingStorage::Lender lender, std::shared_ptr<boxpp::HttpTransport> transport) noexcept;
  Billing(const Billing&)            = delete;
  Billing& operator=(const Billing&) = delete;
  ~Billing() noexcept;

  const BillingSettings& settings() const noexcept;
  const BillingStorage& storage() const noexcept;
  const ledger::LedgerPort& ledger() const noexcept;
  const PlayerDirectory& players() const noexcept;
  money::Exchange& exchange() noexcept;
  /// The transport every client shares; a provider wraps it in its signing transport.
  const std::shared_ptr<boxpp::HttpTransport>& transport() const noexcept;

  /// The provider's integration; nullptr for a provider billing has none for (1-4, retired before it).
  ProviderIntegration* integration(billing_api::PspId provider) const noexcept;

private:
  BillingSettings settings_;
  BillingStorage storage_;
  std::shared_ptr<boxpp::HttpTransport> transport_;
  ledger::LedgerPort ledger_;
  PlayerDirectory players_;
  money::Exchange exchange_;
  std::map<billing_api::PspId, std::unique_ptr<ProviderIntegration>> integrations_;
};

} // namespace billing
