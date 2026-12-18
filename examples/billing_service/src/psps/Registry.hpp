#pragma once

#include "generated/cpp/enums/PspId.hpp"
#include "psps/PspIntegration.hpp"

#include <map>
#include <memory>

class BillingService;

namespace billing::psps
{

/// Every provider billing integrates, by its PspId (today's switch in requestDepositImpl and
/// finalizeWithdrawalApproval, and the FourBill and Payplace factories, in one place).
std::map<billing_api::PspId, std::unique_ptr<PspIntegration>> getAllIntegrations(BillingService& billing) noexcept;

} // namespace billing::psps
