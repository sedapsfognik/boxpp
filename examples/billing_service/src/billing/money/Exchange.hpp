#pragma once

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include <boxpp/service/Outcome.hpp>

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
  Exchange(const BillingSettings& settings, std::shared_ptr<billing_api::ExchangeRateApiApiClient> api) noexcept;

  /// How many `to` one `from` buys.
  boxpp::Outcome<double> rate(billing_api::Currency from, billing_api::Currency to) noexcept;

  /// `cents` of `from` in `to`: the same amount for the same currency, relabelled for USD → USDT (no
  /// rate; USDT → USD does take one, as today), through UAH's fixed rate when one side is UAH and the
  /// other the base currency, else through rate().
  boxpp::Outcome<std::int64_t> convert(std::int64_t cents, billing_api::Currency from, billing_api::Currency to) noexcept;

  /// convert() from the base currency; refuses an amount in any other currency, as today.
  boxpp::Outcome<std::int64_t> fromBaseToPsp(std::int64_t cents, billing_api::Currency from, billing_api::Currency pspCurrency) noexcept;

  /// convert() to the base currency.
  boxpp::Outcome<std::int64_t> toBase(std::int64_t cents, billing_api::Currency from) noexcept;

  billing_api::Currency baseCurrency() const noexcept;

private:
  std::optional<double> fixedRate(billing_api::Currency from, billing_api::Currency to) const noexcept;
  std::optional<double> cachedRate(const std::string& key) noexcept;
  boxpp::Outcome<double> apiRate(billing_api::Currency from, billing_api::Currency to) noexcept;

  const BillingSettings settings_;
  std::shared_ptr<billing_api::ExchangeRateApiApiClient> api_;
  std::mutex mutex_;
  std::map<std::string, std::pair<double, std::chrono::steady_clock::time_point>> cache_;
};

} // namespace billing::money
