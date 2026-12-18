#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostExchangeRate.hpp"

#include "service/BillingService.hpp"

// POST /exchange_rate on `public` (today's POST /public/exchange_rate). Every failure is today's 400.

BOXPP_HTTP(BillingService, BillingService& service, ExchangeRateQuery body)
{
  return Result::of(service.getExchangeRate(*body));
}
