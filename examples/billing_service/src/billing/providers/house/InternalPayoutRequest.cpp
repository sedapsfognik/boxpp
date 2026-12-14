#include "billing/providers/house/InternalPayoutRequest.hpp"

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"

#include <boxpp/CheckedAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::providers::house
{

std::string cardWithoutSpaces(const std::string& cardNumber) noexcept
{
  std::string digits;
  for (const char character : cardNumber)
  {
    if (character != ' ')
    {
      digits.push_back(character);
    }
  }
  return digits;
}

std::string maskedCard(const std::string& cardNumber) noexcept
{
  const std::uint64_t size = cardNumber.size();
  if (size < 10)
  {
    return std::string(size, '*');
  }
  return std::string(boxpp::slice(cardNumber, 0, 6)) + "+" + std::string(boxpp::slice(cardNumber, size - 4, 4));
}

std::string payoutRequestText(std::int64_t uahCents, const std::string& cardNumber, const std::string& paymentUuid) noexcept
{
  // TODO(billing): the amount is sent in whole hryvnias, the kopecks cut off (integer division, bug M12);
  // kept. Today: InternalPp.cpp:92.
  // TODO(billing): the currency is UAH, hard-coded; kept. Today: InternalPp.cpp:79, 93.
  // TODO(billing): review — changed from today: the card is kept masked (first 6 + last 4), not in full; the
  // operator who pays it outside billing needs the full number from elsewhere. Today: InternalPp.cpp:33-34, 95.
  const nlohmann::json parameters = {
    {"amount", std::to_string(uahCents / 100)},
    {"currency", billing_api::toStringStd(billing_api::Currency::UAH)},
    {"details[card]", maskedCard(cardWithoutSpaces(cardNumber))},
    {"method", "card"},
    {"paymentNo", paymentUuid},
  };
  // TODO(billing): stored as a one-element array, as today's json_t{ params } makes it (bug M12); kept.
  // Today: InternalPp.cpp:108.
  return nlohmann::json::array({parameters}).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace billing::providers::house
