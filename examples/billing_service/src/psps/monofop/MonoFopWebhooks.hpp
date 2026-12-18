#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/models/psps/MonoFopInvoiceWebhook.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

class BillingService;

namespace billing::psps::monofop
{

// What Monobank's invoice-status webhook for a MonoFop deposit records (today's
// processCastaPayMonoFopDepositWebhook and MonoFopPp::processDepositWebhook, DepositAPI.cpp:1316-1383,
// MonoFopPp.cpp:63-270), once MonoFopIntegration has checked X-Sign over the body as received and found the
// deposit by the uuid at the end of `destination`.

/// The body as Monobank's invoice: a BadRequest when it isn't JSON, Internal when it doesn't read as the
/// invoice (today's 500).
boxpp::ServiceResult<MonoFopInvoiceWebhook> getInvoice(const std::string& body) noexcept;

/// The deposit `transactionUuid`'s next row for `invoice`'s status, the payment locked, its order checked;
/// `success` credits `requestedCents` (what the player requested), converted to the base currency. `body`
/// is stored as received. Its ledger posting is delivered after the commit. Nothing on success; a
/// BadRequest for what today answered 400, Internal for today's 500s (a failed conversion after its row is
/// committed).
std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing,
                                                         const boxpp::Uuid& transactionUuid,
                                                         std::int64_t requestedCents,
                                                         const MonoFopInvoiceWebhook& invoice,
                                                         const std::string& body) noexcept;

} // namespace billing::psps::monofop
