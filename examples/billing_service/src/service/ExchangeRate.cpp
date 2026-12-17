#include "billing/catalog/ExchangeRates.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<ExchangeRateAnswer> BillingService::exchangeRate(const ExchangeRateQuery& query) noexcept
{
  return answered(billing::catalog::exchangeRate(*this, query), as400);
}
