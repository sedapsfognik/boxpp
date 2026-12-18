#include "generated/cpp/enums/PspIdConversions.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <optional>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's POST /private/psp (GE:41-96): the provider (active) and its one hints row in its currency. A refusal
// answers 400, a database that failed 503. TODO(billing): review — changed from today: today's two inserts ran
// without a transaction (bug B13) and the id was AUTO_INCREMENT; here both are one transaction, the id is the
// request's, and an existing id is a 400.

boxpp::ServiceResult<PspRef> BillingService::addPsp(const PspCreate& psp) noexcept
{
  return answered(getStorage().write<PspRef>(
                    [&psp](billing::BillingTx& tx) -> boxpp::ServiceResult<PspRef>
                    {
                      const boxpp::StorageResult<std::optional<PspData>> existing = tx.getPsp(psp.id());
                      if (!existing.ok())
                      {
                        return boxpp::ServiceResult<PspRef>::ofError(boxpp::asServiceError(boxpp::errorOf(existing)));
                      }

                      if (const std::optional<boxpp::ServiceError> refused = addPspRefusal(psp, *existing.value))
                      {
                        return boxpp::ServiceResult<PspRef>::ofError(*refused);
                      }

                      if (const boxpp::StorageResult<void> added = tx.addPsp(psp); !added.ok())
                      {
                        return boxpp::ServiceResult<PspRef>::ofError(boxpp::asServiceError(boxpp::errorOf(added)));
                      }

                      return boxpp::ServiceResult<PspRef>::of(getPspRef(psp.id()));
                    }),
                  as400Or503);
}

std::optional<boxpp::ServiceError> BillingService::addPspRefusal(const PspCreate& psp, const std::optional<PspData>& existing) noexcept
{
  return existing ? std::optional<boxpp::ServiceError>(billing::badRequest("payment provider " + billing_api::toStringStd(psp.id()) + " already exists"))
                  : std::nullopt;
}
