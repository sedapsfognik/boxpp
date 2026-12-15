#include "billing/catalog/ProviderAdmin.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/storage/ProviderCatalog.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/ProviderInfoValidator.hpp"
#include "generated/cpp/models/ProviderRefValidator.hpp"
#include "generated/cpp/models/ProvidersInfoValidator.hpp"

#include <optional>
#include <vector>

namespace billing::catalog
{

namespace
{

ProviderRef refOf(billing_api::PspId id) noexcept
{
  return expectValid(ProviderRefValidator::create(ProviderRef::Fields{.id = id}), "ProviderRef");
}

ProviderInfo infoOf(const PaymentProviderData& provider, const ProviderHintsData& hints) noexcept
{
  return expectValid(ProviderInfoValidator::create(ProviderInfo::Fields{
                       .id                    = provider.id(),
                       .name                  = provider.name(),
                       .currency_id           = hints.currency_id(),
                       .min_deposit           = hints.min_deposit(),
                       .max_deposit           = hints.max_deposit(),
                       .default_deposit       = hints.default_deposit(),
                       .withdrawal_steps      = hints.withdrawal_steps(),
                       .max_withdrawal        = hints.max_withdrawal(),
                       .default_withdrawal    = hints.default_withdrawal(),
                       .logo_url              = provider.logo_url(),
                       .exposure_rule_applies = provider.exposure_rule_applies(),
                       .active                = provider.active(),
                     }),
                     "ProviderInfo");
}

} // namespace

Outcome<ProviderRef> addProvider(Billing& billing, const ProviderCreate& provider) noexcept
{
  return billing.storage().write<ProviderRef>(
    [&provider](BillingTx& tx) -> Outcome<ProviderRef>
    {
      const Outcome<std::optional<PaymentProviderData>> existing = storage::provider(tx, provider.id());
      if (!existing.ok())
      {
        return Outcome<ProviderRef>::fail(*existing.failure);
      }
      if (*existing.value)
      {
        return Outcome<ProviderRef>::fail(badRequest("payment provider " + billing_api::toStringStd(provider.id()) + " already exists"));
      }
      if (const std::optional<BillingFailure> added = storage::addProvider(tx, provider))
      {
        return Outcome<ProviderRef>::fail(*added);
      }
      return Outcome<ProviderRef>::of(refOf(provider.id()));
    });
}

Outcome<ProviderRef> updateProvider(Billing& billing, const ProviderUpdate& update) noexcept
{
  return billing.storage().write<ProviderRef>(
    [&update](BillingTx& tx) -> Outcome<ProviderRef>
    {
      const Outcome<std::optional<PaymentProviderData>> existing = storage::provider(tx, update.id());
      if (!existing.ok())
      {
        return Outcome<ProviderRef>::fail(*existing.failure);
      }
      const Outcome<std::vector<ProviderHintsData>> hints = storage::hintsOf(tx, update.id());
      if (!hints.ok())
      {
        return Outcome<ProviderRef>::fail(*hints.failure);
      }
      // Today's read joins the provider with its hints rows: no row, or no hints row, is "no such payment provider"
      // (UpdatePaymentProviderErrorCode::InvalidPaymentProvider, GE:97-104). TODO(billing): that enum isn't
      // billing's; the 400 carries no code.
      if (!*existing.value || hints.value->empty())
      {
        return Outcome<ProviderRef>::fail(badRequest("no such payment provider"));
      }
      if ((*existing.value)->archived_at())
      {
        return Outcome<ProviderRef>::fail(internal("Unable to update archived payment provider"));
      }
      if (const std::optional<BillingFailure> updated = storage::updateProvider(tx, update))
      {
        return Outcome<ProviderRef>::fail(*updated);
      }
      // TODO(billing): review — changed from today: today the answer is the new row's new id (bug B12); here the id
      // stays the provider's.
      return Outcome<ProviderRef>::of(refOf(update.id()));
    });
}

Outcome<ProvidersInfo> providersInfo(Billing& billing) noexcept
{
  return billing.storage().read<ProvidersInfo>(
    [](BillingTx& tx) -> Outcome<ProvidersInfo>
    {
      const Outcome<std::vector<PaymentProviderData>> catalog = storage::providers(tx);
      if (!catalog.ok())
      {
        return Outcome<ProvidersInfo>::fail(*catalog.failure);
      }
      std::vector<ProviderInfo> items;
      for (const PaymentProviderData& provider : *catalog.value)
      {
        if (!provider.exposure_rule_applies())
        {
          continue;
        }
        const Outcome<std::vector<ProviderHintsData>> hints = storage::hintsOf(tx, provider.id());
        if (!hints.ok())
        {
          return Outcome<ProvidersInfo>::fail(*hints.failure);
        }
        for (const ProviderHintsData& row : *hints.value)
        {
          items.push_back(infoOf(provider, row));
        }
      }
      return Outcome<ProvidersInfo>::of(expectValid(ProvidersInfoValidator::create(ProvidersInfo::Fields{.payment_providers_info = items}), "ProvidersInfo"));
    });
}

} // namespace billing::catalog
