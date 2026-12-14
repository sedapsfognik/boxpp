#include "billing/money/Exchange.hpp"

#include "billing/core/Failures.hpp"
#include "billing/money/Amounts.hpp"
#include "generated/cpp/clients/ExchangeRateApiApiClient.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/models/rates/ExchangeRatesQueryValidator.hpp"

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

Exchange::Exchange(const BillingSettings& settings, std::shared_ptr<billing_api::ExchangeRateApiApiClient> api) noexcept
  : settings_(settings)
  , api_(std::move(api))
{
}

billing_api::Currency Exchange::baseCurrency() const noexcept
{
  return settings_.base_currency();
}

std::optional<double> Exchange::fixedRate(billing_api::Currency from, billing_api::Currency to) const noexcept
{
  const FixedRates& fixed = settings_.fixed_rates();
  const bool fromUsd      = from == billing_api::Currency::USD;
  const bool toUsd        = to == billing_api::Currency::USD;
  // UAH: the setting is UAH per USD ×100.
  if (fixed.uah_to_usd_rate() && *fixed.uah_to_usd_rate() != 0 &&
      ((fromUsd && to == billing_api::Currency::UAH) || (from == billing_api::Currency::UAH && toUsd)))
  {
    const double rate = hundredths(*fixed.uah_to_usd_rate());
    return fromUsd ? rate : 1.0 / rate;
  }
  // EUR: USD per EUR ×100.
  if (fixed.eur_to_usd_rate() && *fixed.eur_to_usd_rate() != 0 &&
      ((fromUsd && to == billing_api::Currency::EUR) || (from == billing_api::Currency::EUR && toUsd)))
  {
    const double rate = hundredths(*fixed.eur_to_usd_rate());
    return fromUsd ? 1.0 / rate : rate;
  }
  // ARS: the same orientation as EUR. TODO(billing): an integer ×100 can't hold a realistic ARS rate
  // (bug B16); kept.
  if (fixed.ars_to_usd_rate() && *fixed.ars_to_usd_rate() != 0 &&
      ((fromUsd && to == billing_api::Currency::ARS) || (from == billing_api::Currency::ARS && toUsd)))
  {
    const double rate = hundredths(*fixed.ars_to_usd_rate());
    return fromUsd ? 1.0 / rate : rate;
  }
  return std::nullopt;
}

std::optional<double> Exchange::cachedRate(const std::string& key) noexcept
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

Outcome<double> Exchange::apiRate(billing_api::Currency from, billing_api::Currency to) noexcept
{
  const std::string fromName = billing_api::toStringStd(from);
  const std::string toName   = billing_api::toStringStd(to);
  if (!settings_.exchange_rate_api_url() || !settings_.exchange_rate_api_key() ||
      settings_.exchange_rate_api_url()->value() == "INVALID_EXCHANGE_RATE_API_URL" || !api_)
  {
    return Outcome<double>::fail(badRequest("the exchange rate API is not configured"));
  }
  const boxpp::CreateResult<ExchangeRatesQuery> query = ExchangeRatesQueryValidator::create(ExchangeRatesQuery::Fields{
    .access_key = *settings_.exchange_rate_api_key(),
    .base       = fromName,
    .symbols    = toName,
  });
  if (!query.model)
  {
    return Outcome<double>::fail(internal("exchange rate query: " + query.error.value_or("")));
  }
  const boxpp::ClientResult<ExchangeRatesAnswer> answer = api_->latest(*query.model);
  if (!answer.ok() || !answer.data)
  {
    return Outcome<double>::fail(badRequest("exchange rate API: " + answer.error.value_or("no answer")));
  }
  if (!answer.data->success() || !answer.data->rates())
  {
    return Outcome<double>::fail(badRequest("exchange rate API: no success or no rates"));
  }
  const nlohmann::json rates = nlohmann::json::parse(*answer.data->rates(), nullptr, false);
  if (!rates.is_object())
  {
    return Outcome<double>::fail(badRequest("exchange rate API: rates is not an object"));
  }
  const auto found = rates.find(toName);
  if (found == rates.end() || !found->is_number() || found->get<double>() == 0.0)
  {
    return Outcome<double>::fail(badRequest("exchange rate API: no rate of " + toName));
  }
  const double rate = sixDecimals(found->get<double>());
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    cache_.insert_or_assign(fromName + "_to_" + toName + "_exchange_rate",
                            std::make_pair(rate, std::chrono::steady_clock::now() + std::chrono::seconds(settings_.rate_cache_ttl_seconds())));
  }
  return Outcome<double>::of(rate);
}

Outcome<double> Exchange::rate(billing_api::Currency from, billing_api::Currency to) noexcept
{
  if (const std::optional<double> fixed = fixedRate(from, to))
  {
    return Outcome<double>::of(*fixed);
  }
  if (const std::optional<double> cached = cachedRate(billing_api::toStringStd(from) + "_to_" + billing_api::toStringStd(to) + "_exchange_rate"))
  {
    return Outcome<double>::of(*cached);
  }
  return apiRate(from, to);
}

Outcome<std::int64_t> Exchange::convert(std::int64_t cents, billing_api::Currency from, billing_api::Currency to) noexcept
{
  if (from == to || (from == billing_api::Currency::USD && to == billing_api::Currency::USDT))
  {
    return Outcome<std::int64_t>::of(cents);
  }
  const billing_api::Currency base        = settings_.base_currency();
  const std::optional<std::uint32_t>& uah = settings_.fixed_rates().uah_to_usd_rate();
  const double major                      = static_cast<double>(cents) / 100.0;
  // TODO(billing): this fast path assumes the base currency is USD (bug B17); kept.
  if (uah && *uah != 0 && ((from == billing_api::Currency::UAH && to == base) || (to == billing_api::Currency::UAH && from == base)))
  {
    const double rate = hundredths(*uah);
    return Outcome<std::int64_t>::of(centsOfMajor(from == billing_api::Currency::UAH ? major / rate : major * rate));
  }
  const Outcome<double> rateOutcome = rate(from, to);
  if (!rateOutcome.ok())
  {
    return Outcome<std::int64_t>::fail(*rateOutcome.failure);
  }
  return Outcome<std::int64_t>::of(centsOfMajor(major * *rateOutcome.value));
}

Outcome<std::int64_t> Exchange::fromBaseToProvider(std::int64_t cents, billing_api::Currency from, billing_api::Currency providerCurrency) noexcept
{
  if (from != settings_.base_currency())
  {
    return Outcome<std::int64_t>::fail(
      badRequest(billing_api::DepositErrorCode::DepositCurrencyConversionFailed, "funds are not in the base currency: " + billing_api::toStringStd(from)));
  }
  return convert(cents, from, providerCurrency);
}

Outcome<std::int64_t> Exchange::toBase(std::int64_t cents, billing_api::Currency from) noexcept
{
  return convert(cents, from, settings_.base_currency());
}

} // namespace billing::money
