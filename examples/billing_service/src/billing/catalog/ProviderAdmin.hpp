#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/ProviderRef.hpp"
#include "generated/cpp/models/ProvidersInfo.hpp"
#include "generated/cpp/models/requests/ProviderCreate.hpp"
#include "generated/cpp/models/requests/ProviderUpdate.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::catalog
{

// The admin API of the provider catalog (today's GE:41-149 and TPP:613-654; §1.6).

/// Today's POST /private/payment_provider: the provider (active) and its one hints row in its currency.
/// TODO(billing): review — changed from today: today's two inserts ran without a transaction (bug B13) and the id
/// was AUTO_INCREMENT; here both are one transaction, the id is the request's, and an existing id is a 400.
Outcome<ProviderRef> addProvider(Billing& billing, const ProviderCreate& provider) noexcept;

/// Today's PUT /private/payment_provider: 400 for a provider without a hints row ("no such payment provider"), an
/// archived one Internal ("Unable to update archived payment provider", today's generic 500), else the provider and
/// its hints row changed in place (storage::updateProvider; bug B12 fixed there).
Outcome<ProviderRef> updateProvider(Billing& billing, const ProviderUpdate& update) noexcept;

/// Today's POST /private/payment_providers_info (TPP:613-654, BS:329-362): every provider the exposure rule applies
/// to, one item per hints row, archived ones included.
Outcome<ProvidersInfo> providersInfo(Billing& billing) noexcept;

} // namespace billing::catalog
