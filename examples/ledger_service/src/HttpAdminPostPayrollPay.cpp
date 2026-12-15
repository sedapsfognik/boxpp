#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPayrollPay.hpp"

#include "LedgerService.hpp"

// POST /payroll/pay on the `admin` server - pay (or take back) money for work.
// Payroll: house_payroll_expense ↔ available.

BOXPP_HTTP(LedgerService, LedgerService& service, PayrollPaid items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::payrollPaid));
}
