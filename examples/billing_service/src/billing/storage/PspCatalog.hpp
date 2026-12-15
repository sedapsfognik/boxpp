#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/requests/PspCreate.hpp"
#include "generated/cpp/models/requests/PspUpdate.hpp"
#include "generated/cpp/models/storage/CountryTaxData.hpp"
#include "generated/cpp/models/storage/PspData.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"
#include "generated/cpp/types/CountryId.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <optional>
#include <vector>

namespace billing::storage
{

// psp, hints_per_currency_per_psp, psp_per_country,
// psp_per_player and country_tax: the providers and what they allow.

Outcome<std::optional<PspData>> psp(BillingTx& tx, billing_api::PspId id) noexcept;

/// Every provider, archived ones too.
Outcome<std::vector<PspData>> psps(BillingTx& tx) noexcept;

/// The provider's hints row for a player currency, std::nullopt when it has none.
Outcome<std::optional<PspHintsData>> hints(BillingTx& tx, billing_api::PspId id, billing_api::Currency currency) noexcept;

/// Every hints row of a provider (its player currencies).
Outcome<std::vector<PspHintsData>> hintsOf(BillingTx& tx, billing_api::PspId id) noexcept;

/// The cashier's rows for a player (today's GET /public/psps query): active, not archived
/// providers with a live row for the player's traffic country, and either no live per-player rows or
/// one for this player; one hints row each (several per provider when it has several currencies).
Outcome<std::vector<PspHintsData>> visibleHints(BillingTx& tx, const billing_api::CountryId& country, const billing_api::PlayerId& player) noexcept;

/// The provider's withholding taxes for a country (country_tax joined with the provider's currency and
/// its per-country row, as today's PspMysqlImpl).
Outcome<std::vector<CountryTaxData>> countryTaxes(BillingTx& tx, billing_api::PspId id, const billing_api::CountryId& country) noexcept;

/// Adds a provider and its one hints row (in its own currency, as today).
std::optional<BillingFailure> addPsp(BillingTx& tx, const PspCreate& psp) noexcept;

/// Changes a provider in place and its hints row in its currency. TODO(billing): today this archives
/// the row and inserts a new id (bug B12); here the row is updated.
std::optional<BillingFailure> updatePsp(BillingTx& tx, const PspUpdate& update) noexcept;

} // namespace billing::storage
