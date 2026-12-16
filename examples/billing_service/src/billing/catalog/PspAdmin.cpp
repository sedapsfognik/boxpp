#include "billing/catalog/PspAdmin.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/PspInfoValidator.hpp"
#include "generated/cpp/models/PspRefValidator.hpp"
#include "generated/cpp/models/PspsInfoValidator.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::catalog
{

namespace
{

PspRef refOf(billing_api::PspId id) noexcept
{
  return expectValid(PspRefValidator::create({.id = id}), "PspRef");
}

PspInfo infoOf(const PspData& psp, const PspHintsData& hints) noexcept
{
  return expectValid(PspInfoValidator::create({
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

boxpp::Outcome<PspRef> addPsp(BillingService& billing, const PspCreate& psp) noexcept
{
  return billing.storage().write<PspRef>(
    [&psp](BillingTx& tx) -> boxpp::Outcome<PspRef>
    {
      const boxpp::Outcome<std::optional<PspData>> existing = boxpp::Outcome<std::optional<PspData>>::of(tx.psp(psp.id()));
      if (!existing.ok())
      {
        return boxpp::Outcome<PspRef>::fail(*existing.failure);
      }

      if (*existing.value)
      {
        return boxpp::Outcome<PspRef>::fail(badRequest("payment provider " + billing_api::toStringStd(psp.id()) + " already exists"));
      }

      if (const boxpp::StorageResult<void> added = tx.addPsp(psp); !added.ok())
      {
        return boxpp::Outcome<PspRef>::fail(boxpp::asFailure(boxpp::failureOf(added)));
      }

      return boxpp::Outcome<PspRef>::of(refOf(psp.id()));
    });
}

boxpp::Outcome<PspRef> updatePsp(BillingService& billing, const PspUpdate& update) noexcept
{
  return billing.storage().write<PspRef>(
    [&update](BillingTx& tx) -> boxpp::Outcome<PspRef>
    {
      const boxpp::Outcome<std::optional<PspData>> existing = boxpp::Outcome<std::optional<PspData>>::of(tx.psp(update.id()));
      if (!existing.ok())
      {
        return boxpp::Outcome<PspRef>::fail(*existing.failure);
      }

      const boxpp::Outcome<std::vector<PspHintsData>> hints = boxpp::Outcome<std::vector<PspHintsData>>::of(tx.hintsOf(update.id()));
      if (!hints.ok())
      {
        return boxpp::Outcome<PspRef>::fail(*hints.failure);
      }

      // Today's read joins the provider with its hints rows: no row, or no hints row, is "no such payment provider"
      // (UpdatePspErrorCode::InvalidPsp, GE:97-104). TODO(billing): that enum isn't
      // billing's; the 400 carries no code.
      if (!*existing.value || hints.value->empty())
      {
        return boxpp::Outcome<PspRef>::fail(badRequest("no such payment provider"));
      }

      if ((*existing.value)->archived_at())
      {
        return boxpp::Outcome<PspRef>::fail(internal("Unable to update archived payment provider"));
      }

      if (const boxpp::StorageResult<void> updated = tx.updatePsp(update); !updated.ok())
      {
        return boxpp::Outcome<PspRef>::fail(boxpp::asFailure(boxpp::failureOf(updated)));
      }

      // TODO(billing): review — changed from today: today the answer is the new row's new id (bug B12); here the id
      // stays the provider's.
      return boxpp::Outcome<PspRef>::of(refOf(update.id()));
    });
}

boxpp::Outcome<PspsInfo> pspsInfo(BillingService& billing) noexcept
{
  return billing.storage().read<PspsInfo>(
    [](BillingTx& tx) -> boxpp::Outcome<PspsInfo>
    {
      const boxpp::Outcome<std::vector<PspData>> catalog = boxpp::Outcome<std::vector<PspData>>::of(tx.psps());
      if (!catalog.ok())
      {
        return boxpp::Outcome<PspsInfo>::fail(*catalog.failure);
      }

      std::vector<PspInfo> items;
      for (const PspData& psp : *catalog.value)
      {
        if (!psp.exposure_rule_applies())
        {
          continue;
        }

        const boxpp::Outcome<std::vector<PspHintsData>> hints = boxpp::Outcome<std::vector<PspHintsData>>::of(tx.hintsOf(psp.id()));
        if (!hints.ok())
        {
          return boxpp::Outcome<PspsInfo>::fail(*hints.failure);
        }

        for (const PspHintsData& row : *hints.value)
        {
          items.push_back(infoOf(psp, row));
        }
      }

      return boxpp::Outcome<PspsInfo>::of(expectValid(PspsInfoValidator::create({.psps_info = items}), "PspsInfo"));
    });
}

} // namespace billing::catalog
