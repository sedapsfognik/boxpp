#include "psps/payplace/PayplaceAmounts.hpp"

#include "logic/money/Amounts.hpp"

#include <charconv>

#include <boxpp/CheckedAccess.hpp>

namespace billing::psps::payplace
{

namespace
{

/// The largest whole major amount whose cents an int64 holds.
constexpr double largestMajor = 92233720368547.0;

bool onlyDigits(std::string_view text) noexcept
{
  for (const char character : text)
  {
    if (character < '0' || character > '9')
    {
      return false;
    }
  }

  return true;
}

} // namespace

std::string getAmountText(std::int64_t cents) noexcept
{
  return money::getDecimalText(cents);
}

std::optional<std::int64_t> getWholeMajorCents(double major) noexcept
{
  if (!(major >= -largestMajor && major <= largestMajor))
  {
    return std::nullopt;
  }

  return static_cast<std::int64_t>(major) * 100;
}

std::optional<std::int64_t> getPaidCents(const PayplaceInvoiceAttributes& attributes) noexcept
{
  if (attributes.processed_amount())
  {
    return getWholeMajorCents(*attributes.processed_amount());
  }

  return getInvoiceCents(attributes);
}

std::optional<std::int64_t> getInvoiceCents(const PayplaceInvoiceAttributes& attributes) noexcept
{
  return attributes.amount() ? getWholeMajorCents(*attributes.amount()) : std::optional<std::int64_t>{0};
}

std::optional<std::int64_t> getFeeCents(const PayplaceInvoiceAttributes& attributes) noexcept
{
  return attributes.fee() ? getWholeMajorCents(*attributes.fee()) : std::optional<std::int64_t>{0};
}

std::optional<std::int64_t> getCentsOfDecimalText(std::string_view text) noexcept
{
  if (text.empty())
  {
    return 0;
  }

  const std::uint64_t dot         = text.find('.');
  const std::string_view whole    = dot == std::string_view::npos ? text : boxpp::slice(text, 0, dot);
  const std::string_view fraction = dot == std::string_view::npos ? std::string_view{} : boxpp::slice(text, dot + 1);
  const std::string_view kept     = boxpp::slice(fraction, 0, 2);
  const std::string digits        = std::string(whole.empty() ? std::string_view("0") : whole) + std::string(kept) + std::string(2 - kept.size(), '0');
  if (!onlyDigits(whole) || !onlyDigits(fraction))
  {
    return std::nullopt;
  }

  std::int64_t cents                = 0;
  const std::from_chars_result read = std::from_chars(digits.data(), digits.data() + digits.size(), cents);
  if (read.ec != std::errc{} || read.ptr != digits.data() + digits.size())
  {
    return std::nullopt;
  }

  return cents;
}

} // namespace billing::psps::payplace
