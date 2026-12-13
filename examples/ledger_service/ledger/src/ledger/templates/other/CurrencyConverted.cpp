#include "OtherShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

#include <cstdint>
#include <string>

namespace ledger::templates::currency
{

namespace
{

// The caller's rate as the entry's metadata: a JSON object of strings, {"rate":"…"}, quotes and
// backslashes escaped and control characters dropped (the form the journal has always kept).
std::string rateMetadata(const std::string& rate) noexcept
{
  std::string out = "{\"rate\":\"";
  for (const char ch : rate)
  {
    if (ch == '"' || ch == '\\')
    {
      out += '\\';
    }
    if (static_cast<std::uint8_t>(ch) >= 0x20)
    {
      out += ch;
    }
  }
  return out + "\"}";
}

} // namespace

R converted(const CurrencyConverted& request) noexcept
{
  const MoneyConfig fromMoneyConfig = moneyConfigOf(request.from());
  const MoneyConfig toMoneyConfig   = moneyConfigOf(request.to());
  if (fromMoneyConfig == toMoneyConfig)
  {
    return R::fail("a conversion needs two different money configs");
  }
  return spec({
    .template_id      = JournalTemplate::CurrencyConverted,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::CurrencyConverted,
    .idempotency_key  = request.idempotency_key(),
    .metadata         = rateMetadata(request.rate()),
    .transfers = {transfer(playerAvailableAccount(request.player_id(), fromMoneyConfig), houseFxPositionAccount(fromMoneyConfig), request.from().amount()),
                  transfer(houseFxPositionAccount(toMoneyConfig), playerAvailableAccount(request.player_id(), toMoneyConfig), request.to().amount())},
  });
}

} // namespace ledger::templates::currency
