#include "billing/catalog/PspAdmin.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/storage/PspCatalog.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/PspInfoValidator.hpp"
#include "generated/cpp/models/PspRefValidator.hpp"
#include "generated/cpp/models/PspsInfoValidator.hpp"

#include <optional>
#include <vector>

namespace billing::catalog
{

namespace
{

PspRef refOf(billing_api::PspId id) noexcept
{
  return expectValid(PspRefValidator::create(PspRef::Fields{.id = id}), "PspRef");
}

PspInfo infoOf(const PspData& psp, const PspHintsData& hints) noexcept
{
  return expectValid(PspInfoValidator::create(PspInfo::Fields{
                       .id                    = psp.id(),
                       .name                  = psp.name(),
                       .currency_id           = hints.currency_id(),
                       .min_deposit           = hints.min_deposit(),
                       .max_deposit           = hints.max_deposit(),
                       .default_deposit       = hints.default_deposit(),
                       .withdrawal_steps      = hints.withdrawal_steps(),
                       .max_withdrawal        = hints.max_withdrawal(),
                       .default_withdrawal    = hints.default_withdrawal(),
                       .logo_url              = psp.logo_url(),
                       .exposure_rule_applies = psp.exposure_rule_applies(),
                       .active                = psp.active(),
                     }),
                     "PspInfo");
}

} // namespace

Outcome<PspRef> addPsp(Billing& billing, const PspCreate& psp) noexcept
{
  return billing.storage().write<PspRef>(
    [&psp](BillingTx& tx) -> Outcome<PspRef>
    {
      const Outcome<std::optional<PspData>> existing = storage::psp(tx, psp.id());
      if (!existing.ok())
      {
        return Outcome<PspRef>::fail(*existing.failure);
      }
      if (*existing.value)
      {
        return Outcome<PspRef>::fail(badRequest("payment provider " + billing_api::toStringStd(psp.id()) + " already exists"));
      }
      if (const std::optional<BillingFailure> added = storage::addPsp(tx, psp))
      {
        return Outcome<PspRef>::fail(*added);
      }
      return Outcome<PspRef>::of(refOf(psp.id()));
    });
}

Outcome<PspRef> updatePsp(Billing& billing, const PspUpdate& update) noexcept
{
  return billing.storage().write<PspRef>(
    [&update](BillingTx& tx) -> Outcome<PspRef>
    {
      const Outcome<std::optional<PspData>> existing = storage::psp(tx, update.id());
      if (!existing.ok())
      {
        return Outcome<PspRef>::fail(*existing.failure);
      }
      const Outcome<std::vector<PspHintsData>> hints = storage::hintsOf(tx, update.id());
      if (!hints.ok())
      {
        return Outcome<PspRef>::fail(*hints.failure);
      }
      // Today's read joins the provider with its hints rows: no row, or no hints row, is "no such payment provider"
      // (UpdatePspErrorCode::InvalidPsp, GE:97-104). TODO(billing): that enum isn't
      // billing's; the 400 carries no code.
      if (!*existing.value || hints.value->empty())
      {
        return Outcome<PspRef>::fail(badRequest("no such payment provider"));
      }
      if ((*existing.value)->archived_at())
      {
        return Outcome<PspRef>::fail(internal("Unable to update archived payment provider"));
      }
      if (const std::optional<BillingFailure> updated = storage::updatePsp(tx, update))
      {
        return Outcome<PspRef>::fail(*updated);
      }
      // TODO(billing): review — changed from today: today the answer is the new row's new id (bug B12); here the id
      // stays the provider's.
      return Outcome<PspRef>::of(refOf(update.id()));
    });
}

Outcome<PspsInfo> pspsInfo(Billing& billing) noexcept
{
  return billing.storage().read<PspsInfo>(
    [](BillingTx& tx) -> Outcome<PspsInfo>
    {
      const Outcome<std::vector<PspData>> catalog = storage::psps(tx);
      if (!catalog.ok())
      {
        return Outcome<PspsInfo>::fail(*catalog.failure);
      }
      std::vector<PspInfo> items;
      for (const PspData& psp : *catalog.value)
      {
        if (!psp.exposure_rule_applies())
        {
          continue;
        }
        const Outcome<std::vector<PspHintsData>> hints = storage::hintsOf(tx, psp.id());
        if (!hints.ok())
        {
          return Outcome<PspsInfo>::fail(*hints.failure);
        }
        for (const PspHintsData& row : *hints.value)
        {
          items.push_back(infoOf(psp, row));
        }
      }
      return Outcome<PspsInfo>::of(expectValid(PspsInfoValidator::create(PspsInfo::Fields{.psps_info = items}), "PspsInfo"));
    });
}

} // namespace billing::catalog
