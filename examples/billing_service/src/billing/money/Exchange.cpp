#include "billing/money/Exchange.hpp"

#include "generated/cpp/clients/ExchangeRateApiApiClient.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/money/Amounts.hpp"

#include <charconv>
#include <cmath>
#include <utility>

#include <nlohmann/json.hpp>

namespace billing::money
{

namespace
{

// The settings' rate ×100 as a rate.
double hundredths(std::uint32_t rate) noexcept
{
  return static_cast<double>(rate) / 100.0;
}

// A rate as today's Redis cache keeps it: std::to_string's 6 decimals, read back.
double sixDecimals(double rate) noexcept
{
  const std::string text = std::to_string(rate);
  double value           = 0;
  std::from_chars(text.data(), text.data() + text.size(), value); // NOLINT: pointer range of the text
  return value;
}

} // namespace

Exchange::Exchange(const BillingSettings& settings, const billing_api::ExchangeRateApiApiClient& api, const ClientSettings& apiSettings) noexcept
  : settings_(settings)
  , api_(api)
  , configured_(apiSettings.apiKey().has_value() && apiSettings.baseUrl() != "INVALID_EXCHANGE_RATE_API_URL")
{
}

billing_api::Currency Exchange::getBaseCurrency() const noexcept
{
  return settings_.baseCurrency();
}

std::optional<double> Exchange::getFixedRate(billing_api::Currency from, billing_api::Currency to) const noexcept
{
  const FixedRates& fixedRates = settings_.fixedRates();
  const bool fromUsd           = from == billing_api::Currency::USD;
  const bool toUsd             = to == billing_api::Currency::USD;
  // UAH: the setting is UAH per USD ×100.
  if (fixedRates.uahToUsdRate() && *fixedRates.uahToUsdRate() != 0 &&
      ((fromUsd && to == billing_api::Currency::UAH) || (from == billing_api::Currency::UAH && toUsd)))
  {
    const double rate = hundredths(*fixedRates.uahToUsdRate());
    return fromUsd ? rate : 1.0 / rate;
  }

  // EUR: USD per EUR ×100.
  if (fixedRates.eurToUsdRate() && *fixedRates.eurToUsdRate() != 0 &&
      ((fromUsd && to == billing_api::Currency::EUR) || (from == billing_api::Currency::EUR && toUsd)))
  {
    const double rate = hundredths(*fixedRates.eurToUsdRate());
    return fromUsd ? 1.0 / rate : rate;
  }

  // ARS: the same orientation as EUR. TODO(billing): an integer ×100 can't hold a realistic ARS rate
  // (bug B16); kept.
  if (fixedRates.arsToUsdRate() && *fixedRates.arsToUsdRate() != 0 &&
      ((fromUsd && to == billing_api::Currency::ARS) || (from == billing_api::Currency::ARS && toUsd)))
  {
    const double rate = hundredths(*fixedRates.arsToUsdRate());
    return fromUsd ? 1.0 / rate : rate;
  }

  return std::nullopt;
}

std::optional<double> Exchange::getCachedRate(const std::string& key) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto found = cache_.find(key);
  if (found == cache_.end())
  {
    return std::nullopt;
  }

  if (std::chrono::steady_clock::now() > found->second.second)
  {
    cache_.erase(found);
    return std::nullopt;
  }

  return found->second.first;
}

boxpp::ServiceResult<double> Exchange::getApiRate(billing_api::Currency from, billing_api::Currency to) noexcept
{
  const std::string fromName = billing_api::toStringStd(from);
  const std::string toName   = billing_api::toStringStd(to);
  if (!configured_)
  {
    return boxpp::ServiceResult<double>::ofError(badRequest("the exchange rate API is not configured"));
  }

  const boxpp::ClientResult<ExchangeRatesAnswer> latestRates = api_.getLatestRates({
    .base    = fromName,
    .symbols = toName,
  });

  if (!latestRates.ok() || !latestRates.data)
  {
    return boxpp::ServiceResult<double>::ofError(badRequest("exchange rate API: " + latestRates.error.value_or("no answer")));
  }

  if (!latestRates.data->success() || !latestRates.data->rates())
  {
    return boxpp::ServiceResult<double>::ofError(badRequest("exchange rate API: no success or no rates"));
  }

  const nlohmann::json rates = nlohmann::json::parse(*latestRates.data->rates(), nullptr, false);
  if (!rates.is_object())
  {
    return boxpp::ServiceResult<double>::ofError(badRequest("exchange rate API: rates is not an object"));
  }

  const auto found = rates.find(toName);
  if (found == rates.end() || !found->is_number() || found->get<double>() == 0.0)
  {
    return boxpp::ServiceResult<double>::ofError(badRequest("exchange rate API: no rate of " + toName));
  }

  const double rate = sixDecimals(found->get<double>());
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    cache_.insert_or_assign(fromName + "_to_" + toName + "_exchange_rate",
                            std::make_pair(rate, std::chrono::steady_clock::now() + std::chrono::seconds(settings_.rateCacheTtlSeconds())));
  }

  return boxpp::ServiceResult<double>::of(rate);
}

boxpp::ServiceResult<double> Exchange::getRate(billing_api::Currency from, billing_api::Currency to) noexcept
{
  if (const std::optional<double> fixedRate = getFixedRate(from, to))
  {
    return boxpp::ServiceResult<double>::of(*fixedRate);
  }

  if (const std::optional<double> cachedRate = getCachedRate(billing_api::toStringStd(from) + "_to_" + billing_api::toStringStd(to) + "_exchange_rate"))
  {
    return boxpp::ServiceResult<double>::of(*cachedRate);
  }

  return getApiRate(from, to);
}

boxpp::ServiceResult<std::int64_t> Exchange::convert(std::int64_t cents, billing_api::Currency from, billing_api::Currency to) noexcept
{
  if (from == to || (from == billing_api::Currency::USD && to == billing_api::Currency::USDT))
  {
    return boxpp::ServiceResult<std::int64_t>::of(cents);
  }

  const billing_api::Currency baseCurrency         = settings_.baseCurrency();
  const std::optional<std::uint32_t>& uahToUsdRate = settings_.fixedRates().uahToUsdRate();
  const double major                               = static_cast<double>(cents) / 100.0;
  // TODO(billing): this fast path assumes the base currency is USD (bug B17); kept.
  if (uahToUsdRate && *uahToUsdRate != 0 &&
      ((from == billing_api::Currency::UAH && to == baseCurrency) || (to == billing_api::Currency::UAH && from == baseCurrency)))
  {
    const double rate = hundredths(*uahToUsdRate);
    return boxpp::ServiceResult<std::int64_t>::of(getCentsOfMajor(from == billing_api::Currency::UAH ? major / rate : major * rate));
  }

  const boxpp::ServiceResult<double> rated = getRate(from, to);
  if (!rated.ok())
  {
    return boxpp::ServiceResult<std::int64_t>::ofError(*rated.error);
  }

  return boxpp::ServiceResult<std::int64_t>::of(getCentsOfMajor(major * *rated.value));
}

boxpp::ServiceResult<std::int64_t> Exchange::getFromBaseToPsp(std::int64_t cents, billing_api::Currency from, billing_api::Currency pspCurrency) noexcept
{
  if (from != settings_.baseCurrency())
  {
    return boxpp::ServiceResult<std::int64_t>::ofError(
      badRequest(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, "funds are not in the base currency: " + billing_api::toStringStd(from)));
  }

  return convert(cents, from, pspCurrency);
}

boxpp::ServiceResult<std::int64_t> Exchange::toBase(std::int64_t cents, billing_api::Currency from) noexcept
{
  return convert(cents, from, settings_.baseCurrency());
}

} // namespace billing::money
