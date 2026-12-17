#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalPay.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /withdrawal/pay on the `admin` server: WithdrawalPaid, the same model and posting as the
// RabbitMQ event. Pending → the provider; fee_to_house stays with the house.

BOXPP_HTTP(LedgerService, LedgerService& service, WithdrawalPaid items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::withdrawalPaid));
}
