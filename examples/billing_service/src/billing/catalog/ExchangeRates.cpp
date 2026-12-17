#include "billing/catalog/ExchangeRates.hpp"

#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/ExchangeRateAnswerValidator.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace billing::catalog
{

boxpp::ServiceResult<ExchangeRateAnswer> exchangeRate(BillingService& billing, const ExchangeRateQuery& query) noexcept
{
  if (query.from_currency() == query.to_currency())
  {
    return boxpp::ServiceResult<ExchangeRateAnswer>::ofError(badRequest("Similar currency types provided"));
  }

  const boxpp::ServiceResult<double> rate = billing.exchange().rate(query.from_currency(), query.to_currency());
  const std::optional<billing_api::ExchangeRate> typed =
    rate.ok() ? billing_api::ExchangeRate::create(*rate.value).value : std::optional<billing_api::ExchangeRate>();
  if (!typed)
  {
    const std::string error = rate.ok() ? "the rate " + std::to_string(*rate.value) + " is not a rate" : rate.error->message();
    return boxpp::ServiceResult<ExchangeRateAnswer>::ofError(
      badRequest("No exchange rate found for 'from_currency': " + std::to_string(static_cast<std::uint32_t>(billing_api::toInt(query.from_currency()))) +
                 " and 'to_currency': " + std::to_string(static_cast<std::uint32_t>(billing_api::toInt(query.to_currency()))) + ". Error: " + error));
  }

  const boxpp::CreateResult<ExchangeRateAnswer> answer = ExchangeRateAnswerValidator::create({.rate = *typed});
  if (!answer.model)
  {
    return boxpp::ServiceResult<ExchangeRateAnswer>::ofError(internal("ExchangeRateAnswer: " + answer.error.value_or("")));
  }

  return boxpp::ServiceResult<ExchangeRateAnswer>::of(*answer.model);
}

} // namespace billing::catalog
