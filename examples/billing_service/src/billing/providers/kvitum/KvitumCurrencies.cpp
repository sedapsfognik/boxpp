#include "billing/providers/kvitum/KvitumCurrencies.hpp"

#include "generated/cpp/enums/KvitumCurrencyCodeConversions.hpp"

#include <charconv>
#include <cstdint>

#include <system_error>

namespace billing::providers::kvitum
{

std::optional<billing_api::KvitumCurrencyCode> kvitumCodeOf(billing_api::Currency currency) noexcept
{
  if (currency == billing_api::Currency::UAH)
  {
    return billing_api::KvitumCurrencyCode::UAH;
  }
  if (currency == billing_api::Currency::USD)
  {
    return billing_api::KvitumCurrencyCode::USD;
  }
  if (currency == billing_api::Currency::EUR)
  {
    return billing_api::KvitumCurrencyCode::EUR;
  }
  return std::nullopt;
}

billing_api::Currency currencyOf(billing_api::KvitumCurrencyCode code) noexcept
{
  switch (code)
  {
    case billing_api::KvitumCurrencyCode::UAH:
      return billing_api::Currency::UAH;
    case billing_api::KvitumCurrencyCode::USD:
      return billing_api::Currency::USD;
    case billing_api::KvitumCurrencyCode::EUR:
      return billing_api::Currency::EUR;
  }
  return billing_api::Currency::UAH;
}

std::optional<billing_api::Currency> currencyOfCodeText(std::string_view text) noexcept
{
  // TODO(billing): today boost::lexical_cast<uint_fast16_t> reads it, and a text that isn't a number throws
  // (a 500 like an unknown code's); here both are std::nullopt. Today: KvitumPp.cpp:75.
  std::uint16_t number                = 0;
  const char* const end               = text.data() + text.size(); // NOLINT: from_chars takes a pointer range
  const std::from_chars_result parsed = std::from_chars(text.data(), end, number);
  if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != end)
  {
    return std::nullopt;
  }
  const std::optional<billing_api::KvitumCurrencyCode> code = boxpp::fromInt<billing_api::KvitumCurrencyCode>(number);
  if (!code)
  {
    return std::nullopt;
  }
  return currencyOf(*code);
}

} // namespace billing::providers::kvitum
