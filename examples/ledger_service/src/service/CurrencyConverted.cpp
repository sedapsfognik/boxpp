#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

#include <cstdint>
#include <string>

Receipt LedgerService::currencyConverted(const CurrencyConverted& request) noexcept
{
  return getReceiptOfPosting(planCurrencyConverted(request));
}

namespace ledger::operations::currency
{

namespace
{

// The caller's rate as the entry's metadata: a JSON object of strings, {"rate":"…"}, quotes and
// backslashes escaped and control characters dropped (the form the journal has always kept).
std::string getRateMetadata(const std::string& rate) noexcept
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

} // namespace ledger::operations::currency

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCurrencyConverted(const CurrencyConverted& request) noexcept
{
  const MoneyConfig fromMoneyConfig = ledger::operations::getMoneyConfig(request.from());
  const MoneyConfig toMoneyConfig   = ledger::operations::getMoneyConfig(request.to());
  if (fromMoneyConfig == toMoneyConfig)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("a conversion needs two different money configs");
  }

  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::CurrencyConverted,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = ledger::UpdateBalanceReason::CurrencyConverted,
    .idempotencyKey   = request.idempotencyKey(),
    .metadata         = ledger::operations::currency::getRateMetadata(request.rate()),
    .transfers        = {ledger::operations::transfer(ledger::operations::getPlayerAvailableAccount(request.playerId(), fromMoneyConfig),
                                               ledger::operations::getHouseFxPositionAccount(fromMoneyConfig, request.playerId()),
                                               request.from().amount()),
                         ledger::operations::transfer(ledger::operations::getHouseFxPositionAccount(toMoneyConfig, request.playerId()),
                                               ledger::operations::getPlayerAvailableAccount(request.playerId(), toMoneyConfig),
                                               request.to().amount())},
  });
}
