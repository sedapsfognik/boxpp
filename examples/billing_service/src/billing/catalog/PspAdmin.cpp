#include "billing/catalog/PspAdmin.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/PspInfoValidator.hpp"
#include "generated/cpp/models/PspRefValidator.hpp"
#include "generated/cpp/models/PspsInfoValidator.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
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

boxpp::ServiceResult<PspRef> addPsp(BillingService& billing, const PspCreate& psp) noexcept
{
  return billing.storage().write<PspRef>(
    [&psp](BillingTx& tx) -> boxpp::ServiceResult<PspRef>
    {
      const boxpp::StorageResult<std::optional<PspData>> existing = tx.psp(psp.id());
      if (!existing.ok())
      {
        return boxpp::ServiceResult<PspRef>::ofError(boxpp::errorOf(existing));
      }

      if (*existing.value)
      {
        return boxpp::ServiceResult<PspRef>::ofError(badRequest("payment provider " + billing_api::toStringStd(psp.id()) + " already exists"));
      }

      if (const boxpp::StorageResult<void> added = tx.addPsp(psp); !added.ok())
      {
        return boxpp::ServiceResult<PspRef>::ofError(boxpp::asServiceError(boxpp::errorOf(added)));
      }

      return boxpp::ServiceResult<PspRef>::of(refOf(psp.id()));
    });
}

boxpp::ServiceResult<PspRef> updatePsp(BillingService& billing, const PspUpdate& update) noexcept
{
  return billing.storage().write<PspRef>(
    [&update](BillingTx& tx) -> boxpp::ServiceResult<PspRef>
    {
      const boxpp::StorageResult<std::optional<PspData>> existing = tx.psp(update.id());
      if (!existing.ok())
      {
        return boxpp::ServiceResult<PspRef>::ofError(boxpp::errorOf(existing));
      }

      const boxpp::StorageResult<std::vector<PspHintsData>> hints = tx.hintsOf(update.id());
      if (!hints.ok())
      {
        return boxpp::ServiceResult<PspRef>::ofError(boxpp::errorOf(hints));
      }

      // Today's read joins the provider with its hints rows: no row, or no hints row, is "no such payment provider"
      // (UpdatePspErrorCode::InvalidPsp, GE:97-104). TODO(billing): that enum isn't
      // billing's; the 400 carries no code.
      if (!*existing.value || hints.value->empty())
      {
        return boxpp::ServiceResult<PspRef>::ofError(badRequest("no such payment provider"));
      }

      if ((*existing.value)->archived_at())
      {
        return boxpp::ServiceResult<PspRef>::ofError(internal("Unable to update archived payment provider"));
      }

      if (const boxpp::StorageResult<void> updated = tx.updatePsp(update); !updated.ok())
      {
        return boxpp::ServiceResult<PspRef>::ofError(boxpp::asServiceError(boxpp::errorOf(updated)));
      }

      // TODO(billing): review — changed from today: today the answer is the new row's new id (bug B12); here the id
      // stays the provider's.
      return boxpp::ServiceResult<PspRef>::of(refOf(update.id()));
    });
}

boxpp::ServiceResult<PspsInfo> pspsInfo(BillingService& billing) noexcept
{
  return billing.storage().read<PspsInfo>(
    [](BillingTx& tx) -> boxpp::ServiceResult<PspsInfo>
    {
      const boxpp::StorageResult<std::vector<PspData>> catalog = tx.psps();
      if (!catalog.ok())
      {
        return boxpp::ServiceResult<PspsInfo>::ofError(boxpp::errorOf(catalog));
      }

      std::vector<PspInfo> items;
      for (const PspData& psp : *catalog.value)
      {
        if (!psp.exposure_rule_applies())
        {
          continue;
        }

        const boxpp::StorageResult<std::vector<PspHintsData>> hints = tx.hintsOf(psp.id());
        if (!hints.ok())
        {
          return boxpp::ServiceResult<PspsInfo>::ofError(boxpp::errorOf(hints));
        }

        for (const PspHintsData& row : *hints.value)
        {
          items.push_back(infoOf(psp, row));
        }
      }

      return boxpp::ServiceResult<PspsInfo>::of(expectValid(PspsInfoValidator::create({.psps_info = items}), "PspsInfo"));
    });
}

} // namespace billing::catalog
