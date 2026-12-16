#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

#include <cstdint>
#include <string>

namespace ledger::operations::currency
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
    .operation_id      = LedgerOperation::CurrencyConverted,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::CurrencyConverted,
    .idempotency_key   = request.idempotency_key(),
    .metadata          = rateMetadata(request.rate()),
    .transfers =
      {transfer(
         playerAvailableAccount(request.player_id(), fromMoneyConfig), houseFxPositionAccount(fromMoneyConfig, request.player_id()), request.from().amount()),
       transfer(houseFxPositionAccount(toMoneyConfig, request.player_id()), playerAvailableAccount(request.player_id(), toMoneyConfig), request.to().amount())},
  });
}

} // namespace ledger::operations::currency
