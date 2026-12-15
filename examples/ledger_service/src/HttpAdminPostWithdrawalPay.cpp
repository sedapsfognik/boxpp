#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalPay.hpp"

#include "LedgerService.hpp"

// POST /withdrawal/pay on the `admin` server: WithdrawalPaid, the same model and posting as the
// RabbitMQ event. Pending → the provider; fee_to_house stays with the house.

BOXPP_HTTP(LedgerService, LedgerService& service, WithdrawalPaid items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::withdrawalPaid));
}
