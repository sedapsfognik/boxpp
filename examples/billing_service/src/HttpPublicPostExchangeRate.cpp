#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostExchangeRate.hpp"

#include "billing/catalog/ExchangeRates.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /exchange_rate on `public` (today's POST /public/exchange_rate). Every failure is today's 400.

BOXPP_HTTP(BillingService, ExchangeRateQuery, body)
{
  const billing::Outcome<ExchangeRateAnswer> rate = billing::catalog::exchangeRate(billing_service::app(), *body);
  return rate.ok() ? Result::ok(*rate.value) : Result::badRequest(rate.failure->description(), rate.failure->code());
}
