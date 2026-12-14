#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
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
  std::string metadata = "{\"rate\":\"";
  for (const char character : rate)
  {
    if (character == '"' || character == '\\')
    {
      metadata += '\\';
    }
    if (static_cast<std::uint8_t>(character) >= 0x20)
    {
      metadata += character;
    }
  }
  return metadata + "\"}";
}

} // namespace

Result<JournalEntrySpec> converted(const CurrencyConverted& request) noexcept
{
  const MoneyConfig fromMoneyConfig = moneyConfigOf(request.from());
  const MoneyConfig toMoneyConfig   = moneyConfigOf(request.to());
  if (fromMoneyConfig == toMoneyConfig)
  {
    return Result<JournalEntrySpec>::fail("a conversion needs two different money configs");
  }
  return journalEntrySpec({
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
