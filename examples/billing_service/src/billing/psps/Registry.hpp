#pragma once

#include "billing/psps/PspIntegration.hpp"
#include "generated/cpp/enums/PspId.hpp"

#include <map>
#include <memory>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps
{

/// Every provider billing integrates, by its PspId (today's switch in requestDepositImpl and
/// finalizeWithdrawalApproval, and the FourBill and Payplace factories, in one place).
std::map<billing_api::PspId, std::unique_ptr<PspIntegration>> allIntegrations(Billing& billing) noexcept;

} // namespace billing::psps
