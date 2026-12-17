#include "billing/catalog/ExchangeRates.hpp"
#include "billing/catalog/GlobalLimitList.hpp"
#include "billing/catalog/PspAdmin.hpp"
#include "service/BillingService.hpp"

// The catalog: the providers as staff manage them, the global limits and the exchange rates
// (src/billing/catalog/).

boxpp::ServiceResult<ExchangeRateAnswer> BillingService::exchangeRate(const ExchangeRateQuery& query) noexcept
{
  return answered(billing::catalog::exchangeRate(*this, query), as400);
}

boxpp::ServiceResult<GlobalLimits> BillingService::globalLimits() noexcept
{
  return boxpp::ServiceResult<GlobalLimits>::of(billing::catalog::globalLimits(settings()));
}

boxpp::ServiceResult<PspRef> BillingService::addPsp(const PspCreate& psp) noexcept
{
  return answered(billing::catalog::addPsp(*this, psp), as400Or503);
}

boxpp::ServiceResult<PspRef> BillingService::updatePsp(const PspUpdate& update) noexcept
{
  return answered(billing::catalog::updatePsp(*this, update), as400Or503);
}

boxpp::ServiceResult<PspsInfo> BillingService::pspsInfo() noexcept
{
  return answered(billing::catalog::pspsInfo(*this), as503);
}
