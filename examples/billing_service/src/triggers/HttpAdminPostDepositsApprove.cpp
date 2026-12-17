#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostDepositsApprove.hpp"

#include "service/BillingService.hpp"

// POST /deposits/approve on `admin` (today's POST /private/deposit_approve): PRM approves a held Payplace deposit.

BOXPP_HTTP(BillingService, BillingService& service, DepositApproveByPrm body)
{
  return Result::of(service.approveDepositByPrm(*body));
}
