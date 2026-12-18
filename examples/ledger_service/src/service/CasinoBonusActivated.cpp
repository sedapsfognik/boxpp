#include "logic/core/AsResult.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/RefusalWords.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/casino/CasinoWallets.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <string>
#include <vector>

Receipt LedgerService::casinoBonusActivated(const CasinoBonusActivated& request) noexcept
{
  return getReceiptOfPosting(planCasinoBonusActivated(request));
}

namespace ledger::operations::casino
{

namespace
{

// The planner of an activation: refused once the bonus settled or while another bonus of the player
// is live; the deposit's reservation (`depositAccount`, if any) becomes the bonus's principal.
Planner reservationIntoBonus(const CasinoWallet& wallet, const std::optional<Account>& depositAccount) noexcept
{
  return [wallet, depositAccount](const BalanceView& balances) noexcept
  {
    if (balances.getStatus(wallet.live()) != AccountStatus::Open)
    {
      return rejected("the bonus already settled");
    }

    if (balances.getBalance(wallet.slot()) > 0)
    {
      return rejected("another casino bonus of the player is live");
    }

    if (!depositAccount)
    {
      return planned({});
    }

    return balances.getStatus(*depositAccount) == AccountStatus::Open
             ? moves({transferIfAny(*depositAccount, wallet.restricted(), balances.getBalance(*depositAccount))})
             : rejected("the deposit's reservation was released or used by another bonus");
  };
}

} // namespace

} // namespace ledger::operations::casino

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCasinoBonusActivated(const CasinoBonusActivated& request) noexcept
{
  const MoneyConfig& moneyConfig              = request.moneyConfig();
  const std::optional<Funds>& cashoutCap      = request.cashoutCap(); // fixed mode: the cap; freespin mode: none, frozen ledger::at settlement
  const std::optional<boxpp::Uuid>& depositId = request.depositId();  // its reservation becomes the bonus's principal
  if (!ledger::operations::inMoneyConfig(cashoutCap, moneyConfig))
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(ledger::operations::notInBonusMoneyConfig());
  }

  const ledger::Result<ledger::IdempotencyKey> key = ledger::asResult(ledger::IdempotencyKey::create("wallet:" + request.bonusId().value() + ":activate"));
  if (!key.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(key.error);
  }

  const CasinoWallet wallet = ledger::operations::casino::getWallet(request.playerId(), moneyConfig, request.bonusId());

  const std::optional<Account> depositAccount =
    depositId ? std::optional<Account>(ledger::operations::getPlayerBonusDepositAccount(request.playerId(), moneyConfig, *depositId)) : std::nullopt;

  const std::vector<JournalEntryLink> links =
    depositId ? std::vector<JournalEntryLink>{ledger::operations::getBonusLink(request.bonusId()), ledger::operations::getPaymentTransactionLink(*depositId)}
              : std::vector<JournalEntryLink>{ledger::operations::getBonusLink(request.bonusId())};

  const std::vector<TransferLine> transfers =
    cashoutCap ? std::vector<TransferLine>{ledger::operations::transfer(wallet.slotSource(), wallet.slot(), ledger::operations::one()),
                                           ledger::operations::transfer(wallet.slotSource(), wallet.live(), ledger::operations::one()),
                                           ledger::operations::transfer(wallet.allowanceSource(), wallet.allowance(), cashoutCap->amount())}
               : std::vector<TransferLine>{ledger::operations::transfer(wallet.slotSource(), wallet.slot(), ledger::operations::one()),
                                           ledger::operations::transfer(wallet.slotSource(), wallet.live(), ledger::operations::one())};

  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::CasinoBonusActivated,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = ledger::UpdateBalanceReason::CasinoBonusActivated,
      .idempotencyKey   = *key.value,
      .links            = links,
      .transfers        = transfers,
      .reads = depositAccount ? ledger::operations::casino::getWalletReads(wallet, {*depositAccount}) : ledger::operations::casino::getWalletReads(wallet),
      .plannerInput = depositId ? depositId->value() : std::string(),
      .closeAfter   = depositAccount ? std::vector<Account>{*depositAccount} : std::vector<Account>{},
    },
    ledger::operations::casino::reservationIntoBonus(wallet, depositAccount));
}
