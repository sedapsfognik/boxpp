#pragma once

#include "generated/cpp/models/PspRef.hpp"
#include "generated/cpp/models/PspsInfo.hpp"
#include "generated/cpp/models/requests/PspCreate.hpp"
#include "generated/cpp/models/requests/PspUpdate.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::catalog
{

// The admin API of the provider catalog (today's GE:41-149 and TPP:613-654; §1.6).

/// Today's POST /private/psp: the provider (active) and its one hints row in its currency.
/// TODO(billing): review — changed from today: today's two inserts ran without a transaction (bug B13) and the id
/// was AUTO_INCREMENT; here both are one transaction, the id is the request's, and an existing id is a 400.
boxpp::ServiceResult<PspRef> addPsp(BillingService& billing, const PspCreate& psp) noexcept;

/// Today's PUT /private/psp: 400 for a provider without a hints row ("no such payment provider"), an
/// archived one Internal ("Unable to update archived payment provider", today's generic 500), else the provider and
/// its hints row changed in place (BillingTx::updatePsp; bug B12 fixed there).
boxpp::ServiceResult<PspRef> updatePsp(BillingService& billing, const PspUpdate& update) noexcept;

/// Today's POST /private/psps_info (TPP:613-654, BS:329-362): every provider the exposure rule applies
/// to, one item per hints row, archived ones included.
boxpp::ServiceResult<PspsInfo> pspsInfo(BillingService& billing) noexcept;

} // namespace billing::catalog
