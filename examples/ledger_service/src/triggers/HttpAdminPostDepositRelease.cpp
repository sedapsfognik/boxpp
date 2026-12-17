#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRelease.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /deposit/release on the `admin` server: DepositReleased. PRM cleared a held deposit: the whole
// hold repays the player's debt first, the rest becomes available; the hold closes.

BOXPP_HTTP(LedgerService, LedgerService& service, DepositReleased items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::depositReleased));
}
