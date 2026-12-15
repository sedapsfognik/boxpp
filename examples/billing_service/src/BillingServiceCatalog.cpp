#include "BillingService.hpp"
#include "billing/catalog/ExchangeRates.hpp"
#include "billing/catalog/GlobalLimitList.hpp"
#include "billing/catalog/PspAdmin.hpp"

// The catalog: the providers as staff manage them, the global limits and the exchange rates
// (src/billing/catalog/).

boxpp::Outcome<ExchangeRateAnswer> BillingService::exchangeRate(const ExchangeRateQuery& query) noexcept
{
  return answered(billing::catalog::exchangeRate(*this, query), as400);
}

boxpp::Outcome<GlobalLimits> BillingService::globalLimits() noexcept
{
  return boxpp::Outcome<GlobalLimits>::of(billing::catalog::globalLimits(serviceSettings()));
}

boxpp::Outcome<PspRef> BillingService::addPsp(const PspCreate& psp) noexcept
{
  return answered(billing::catalog::addPsp(*this, psp), as400Or503);
}

boxpp::Outcome<PspRef> BillingService::updatePsp(const PspUpdate& update) noexcept
{
  return answered(billing::catalog::updatePsp(*this, update), as400Or503);
}

boxpp::Outcome<PspsInfo> BillingService::pspsInfo() noexcept
{
  return answered(billing::catalog::pspsInfo(*this), as503);
}
