#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/ExchangeRateAnswerValidator.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"

#include <cstdint>
#include <optional>
#include <string>

// Today's POST /public/exchange_rate (getExchangeRate, GE:1328-1371): the rate between two different currencies
// (to_amount = from_amount × rate). Every failure answers 400. TODO(billing): today's 400s carry
// CurrencyErrorCode::InvalidCurrencyType, an enum billing doesn't have; here they carry no code. An unknown
// currency is the request model's 400.

boxpp::ServiceResult<ExchangeRateAnswer> BillingService::getExchangeRate(const ExchangeRateQuery& query) noexcept
{
  if (const std::optional<boxpp::ServiceError> exchangeRefusal = getExchangeRefusal(query))
  {
    return boxpp::ServiceResult<ExchangeRateAnswer>::ofError(as400(*exchangeRefusal));
  }

  const boxpp::ServiceResult<ExchangeRateAnswer> exchangeRateAnswer =
    getExchangeRateAnswer(query, getExchange().getRate(query.from_currency(), query.to_currency()));

  return exchangeRateAnswer.ok() ? exchangeRateAnswer : boxpp::ServiceResult<ExchangeRateAnswer>::ofError(as400(*exchangeRateAnswer.error));
}

std::optional<boxpp::ServiceError> BillingService::getExchangeRefusal(const ExchangeRateQuery& query) noexcept
{
  return query.from_currency() == query.to_currency() ? std::optional<boxpp::ServiceError>(billing::badRequest("Similar currency types provided"))
                                                      : std::nullopt;
}

boxpp::ServiceResult<ExchangeRateAnswer> BillingService::getExchangeRateAnswer(const ExchangeRateQuery& query,
                                                                               const boxpp::ServiceResult<double>& rate) noexcept
{
  const std::optional<billing_api::ExchangeRate> typed =
    rate.ok() ? billing_api::ExchangeRate::create(*rate.value).value : std::optional<billing_api::ExchangeRate>();

  if (!typed)
  {
    const std::string error = rate.ok() ? "the rate " + std::to_string(*rate.value) + " is not a rate" : rate.error->message();
    return boxpp::ServiceResult<ExchangeRateAnswer>::ofError(billing::badRequest(
      "No exchange rate found for 'from_currency': " + std::to_string(static_cast<std::uint32_t>(billing_api::toInt(query.from_currency()))) +
      " and 'to_currency': " + std::to_string(static_cast<std::uint32_t>(billing_api::toInt(query.to_currency()))) + ". Error: " + error));
  }

  const boxpp::CreateResult<ExchangeRateAnswer> answer = ExchangeRateAnswerValidator::create({.rate = *typed});
  if (!answer.model)
  {
    return boxpp::ServiceResult<ExchangeRateAnswer>::ofError(billing::internal("ExchangeRateAnswer: " + answer.error.value_or("")));
  }

  return boxpp::ServiceResult<ExchangeRateAnswer>::of(*answer.model);
}
