#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetHealth.hpp"

#include "generated/cpp/models/BillingHealthValidator.hpp"

// GET /health on the `public` server: the service answers.

BOXPP_HTTP(BillingService)
{
  return Result::ok(BillingHealthValidator::create(std::string("ok")));
}
