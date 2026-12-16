#pragma once

#include "generated/cpp/models/ExchangeRateAnswer.hpp"
#include "generated/cpp/models/requests/ExchangeRateQuery.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::catalog
{

/// Today's POST /public/exchange_rate (getExchangeRate, GE:1328-1371): the rate between two different currencies
/// (to_amount = from_amount × rate). TODO(billing): today's 400s carry CurrencyErrorCode::InvalidCurrencyType, an
/// enum billing doesn't have; here they carry no code. An unknown currency is the request model's 400.
boxpp::ServiceResult<ExchangeRateAnswer> exchangeRate(BillingService& billing, const ExchangeRateQuery& query) noexcept;

} // namespace billing::catalog
