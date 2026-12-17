#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPayrollPay.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /payroll/pay on the `admin` server - pay (or take back) money for work.
// Payroll: house_payroll_expense ↔ available.

BOXPP_HTTP(LedgerService, LedgerService& service, PayrollPaid items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::payrollPaid));
}
