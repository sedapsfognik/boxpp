#include "generated/cpp/models/PspInfoValidator.hpp"
#include "generated/cpp/models/PspsInfoValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <map>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's POST /private/psps_info (TPP:613-654, BS:329-362). Every failure answers 503.

boxpp::ServiceResult<PspsInfo> BillingService::getPspsInfo() noexcept
{
  return answered(getStorage().read<PspsInfo>(
                    [](billing::BillingTx& tx) -> boxpp::ServiceResult<PspsInfo>
                    {
                      const auto psps = OR_503(tx.getPsps());

                      // The hints of every provider the exposure rule applies to: only those are shown.
                      std::map<billing_api::PspId, std::vector<PspHintsData>> hintsByPsp;
                      for (const PspData& psp : psps)
                      {
                        if (!psp.exposureRuleApplies())
                        {
                          continue;
                        }

                        const auto hintsOf = OR_503(tx.getHintsOf(psp.id()));

                        hintsByPsp.insert_or_assign(psp.id(), hintsOf);
                      }

                      return boxpp::ServiceResult<PspsInfo>::of(getPspsInfoOf(psps, hintsByPsp));
                    }),
                  as503);
}

PspsInfo BillingService::getPspsInfoOf(const std::vector<PspData>& catalog, const std::map<billing_api::PspId, std::vector<PspHintsData>>& hintsByPsp) noexcept
{
  std::vector<PspInfo> items;
  for (const PspData& psp : catalog)
  {
    const std::vector<PspHintsData>* const hints = boxpp::valueAt(hintsByPsp, psp.id());
    if (!psp.exposureRuleApplies() || !hints)
    {
      continue;
    }

    for (const PspHintsData& row : *hints)
    {
      items.push_back(billing::expectValid(PspInfoValidator::create({
                                             .id                  = psp.id(),
                                             .name                = psp.name(),
                                             .currencyId          = row.currencyId(),
                                             .minDeposit          = row.minDeposit(),
                                             .maxDeposit          = row.maxDeposit(),
                                             .defaultDeposit      = row.defaultDeposit(),
                                             .withdrawalSteps     = row.withdrawalSteps(),
                                             .maxWithdrawal       = row.maxWithdrawal(),
                                             .defaultWithdrawal   = row.defaultWithdrawal(),
                                             .logoUrl             = psp.logoUrl(),
                                             .exposureRuleApplies = psp.exposureRuleApplies(),
                                             .active              = psp.active(),
                                           }),
                                           "PspInfo"));
    }
  }

  return billing::expectValid(PspsInfoValidator::create({.pspsInfo = items}), "PspsInfo");
}
