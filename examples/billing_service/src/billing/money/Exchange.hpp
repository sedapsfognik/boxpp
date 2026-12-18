#pragma once

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <settings/ClientSettings.hpp>

namespace billing_api
{
class ExchangeRateApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::money
{

/// Today's ExchangeCalculator (docs/source-notes/00-core-deposit-flow.md §5.1): fixed rates from the
/// settings first, then a cached rate, then the exchange-rate API (its generated client). Amounts are
/// minor units of a currency; a conversion rounds as today, std::lrint(major × rate × 100).
/// TODO(billing): today's cache is Redis, shared by every replica; this one is per process, with the
/// same TTL (payments.general.cache_ttl_in_seconds).
class Exchange
{
public:
  /// `api` is the service's `exchange_rates` client and `apiSettings` its settings (the client sends their
  /// api_key as the API's access_key; without one, or with a base_url of INVALID_EXCHANGE_RATE_API_URL, the
  /// API isn't configured, as today).
  Exchange(const BillingSettings& settings, const billing_api::ExchangeRateApiApiClient& api, const ClientSettings& apiSettings) noexcept;

  /// How many `to` one `from` buys.
  boxpp::ServiceResult<double> getRate(billing_api::Currency from, billing_api::Currency to) noexcept;

  /// `cents` of `from` in `to`: the same amount for the same currency, relabelled for USD → USDT (no
  /// rate; USDT → USD does take one, as today), through UAH's fixed rate when one side is UAH and the
  /// other the base currency, else through rate().
  boxpp::ServiceResult<std::int64_t> convert(std::int64_t cents, billing_api::Currency from, billing_api::Currency to) noexcept;

  /// convert() from the base currency; refuses an amount in any other currency, as today.
  boxpp::ServiceResult<std::int64_t> getFromBaseToPsp(std::int64_t cents, billing_api::Currency from, billing_api::Currency pspCurrency) noexcept;

  /// convert() to the base currency.
  boxpp::ServiceResult<std::int64_t> toBase(std::int64_t cents, billing_api::Currency from) noexcept;

  billing_api::Currency getBaseCurrency() const noexcept;

private:
  std::optional<double> getFixedRate(billing_api::Currency from, billing_api::Currency to) const noexcept;
  std::optional<double> getCachedRate(const std::string& key) noexcept;
  boxpp::ServiceResult<double> getApiRate(billing_api::Currency from, billing_api::Currency to) noexcept;

  const BillingSettings settings_;
  const billing_api::ExchangeRateApiApiClient& api_;
  // Whether the API is configured: a key, and not the placeholder address.
  const bool configured_;
  std::mutex mutex_;
  std::map<std::string, std::pair<double, std::chrono::steady_clock::time_point>> cache_;
};

} // namespace billing::money
