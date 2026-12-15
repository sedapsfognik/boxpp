#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/requests/ProviderCreate.hpp"
#include "generated/cpp/models/requests/ProviderUpdate.hpp"
#include "generated/cpp/models/storage/CountryTaxData.hpp"
#include "generated/cpp/models/storage/PaymentProviderData.hpp"
#include "generated/cpp/models/storage/ProviderHintsData.hpp"
#include "generated/cpp/types/CountryId.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <optional>
#include <vector>

namespace billing::storage
{

// payment_provider, hints_per_currency_per_payment_provider, payment_provider_per_country,
// payment_provider_per_player and country_tax: the providers and what they allow.

Outcome<std::optional<PaymentProviderData>> provider(BillingTx& tx, billing_api::PspId id) noexcept;

/// Every provider, archived ones too.
Outcome<std::vector<PaymentProviderData>> providers(BillingTx& tx) noexcept;

/// The provider's hints row for a player currency, std::nullopt when it has none.
Outcome<std::optional<ProviderHintsData>> hints(BillingTx& tx, billing_api::PspId id, billing_api::Currency currency) noexcept;

/// Every hints row of a provider (its player currencies).
Outcome<std::vector<ProviderHintsData>> hintsOf(BillingTx& tx, billing_api::PspId id) noexcept;

/// The cashier's rows for a player (today's GET /public/payment_providers query): active, not archived
/// providers with a live row for the player's traffic country, and either no live per-player rows or
/// one for this player; one hints row each (several per provider when it has several currencies).
Outcome<std::vector<ProviderHintsData>> visibleHints(BillingTx& tx, const billing_api::CountryId& country, const billing_api::PlayerId& player) noexcept;

/// The provider's withholding taxes for a country (country_tax joined with the provider's currency and
/// its per-country row, as today's PaymentProviderMysqlImpl).
Outcome<std::vector<CountryTaxData>> countryTaxes(BillingTx& tx, billing_api::PspId id, const billing_api::CountryId& country) noexcept;

/// Adds a provider and its one hints row (in its own currency, as today).
std::optional<BillingFailure> addProvider(BillingTx& tx, const ProviderCreate& provider) noexcept;

/// Changes a provider in place and its hints row in its currency. TODO(billing): today this archives
/// the row and inserts a new id (bug B12); here the row is updated.
std::optional<BillingFailure> updateProvider(BillingTx& tx, const ProviderUpdate& update) noexcept;

} // namespace billing::storage
