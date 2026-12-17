#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's PUT /private/psp (GE:97-149): the provider and its hints row changed in place (BillingTx::updatePsp;
// bug B12 fixed there). A refusal answers 400, a database that failed 503.

boxpp::ServiceResult<PspRef> BillingService::updatePsp(const PspUpdate& update) noexcept
{
  return answered(storage().write<PspRef>(
                    [&update](billing::BillingTx& tx) -> boxpp::ServiceResult<PspRef>
                    {
                      const boxpp::StorageResult<std::optional<PspData>> existing = tx.psp(update.id());
                      if (!existing.ok())
                      {
                        return boxpp::ServiceResult<PspRef>::ofError(boxpp::asServiceError(boxpp::errorOf(existing)));
                      }

                      const boxpp::StorageResult<std::vector<PspHintsData>> hints = tx.hintsOf(update.id());
                      if (!hints.ok())
                      {
                        return boxpp::ServiceResult<PspRef>::ofError(boxpp::asServiceError(boxpp::errorOf(hints)));
                      }

                      if (const std::optional<boxpp::ServiceError> refused = updatePspRefusal(*existing.value, *hints.value))
                      {
                        return boxpp::ServiceResult<PspRef>::ofError(*refused);
                      }

                      if (const boxpp::StorageResult<void> updated = tx.updatePsp(update); !updated.ok())
                      {
                        return boxpp::ServiceResult<PspRef>::ofError(boxpp::asServiceError(boxpp::errorOf(updated)));
                      }

                      // TODO(billing): review — changed from today: today the answer is the new row's new id (bug
                      // B12); here the id stays the provider's.
                      return boxpp::ServiceResult<PspRef>::of(pspRefOf(update.id()));
                    }),
                  as400Or503);
}

std::optional<boxpp::ServiceError> BillingService::updatePspRefusal(const std::optional<PspData>& existing, const std::vector<PspHintsData>& hints) noexcept
{
  // Today's read joins the provider with its hints rows: no row, or no hints row, is "no such payment provider"
  // (UpdatePspErrorCode::InvalidPsp, GE:97-104). TODO(billing): that enum isn't billing's; the 400 carries no code.
  if (!existing || hints.empty())
  {
    return billing::badRequest("no such payment provider");
  }

  // Today's generic 500.
  if (existing->archived_at())
  {
    return billing::internal("Unable to update archived payment provider");
  }

  return std::nullopt;
}
