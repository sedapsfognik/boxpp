#include "ledger/core/AsResult.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/RefusalWords.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"
#include "ledger/operations/casino/CasinoWallets.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"

#include <optional>
#include <string>
#include <vector>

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
    if (balances.status(wallet.live()) != AccountStatus::Open)
    {
      return rejected("the bonus already settled");
    }

    if (balances.balance(wallet.slot()) > 0)
    {
      return rejected("another casino bonus of the player is live");
    }

    if (!depositAccount)
    {
      return planned({});
    }

    return balances.status(*depositAccount) == AccountStatus::Open
             ? moves({transferIfAny(*depositAccount, wallet.restricted(), balances.balance(*depositAccount))})
             : rejected("the deposit's reservation was released or used by another bonus");
  };
}

} // namespace

Result<JournalEntrySpec> bonusActivated(const CasinoBonusActivated& request) noexcept
{
  const MoneyConfig& moneyConfig              = request.money_config();
  const std::optional<Funds>& cap             = request.cashout_cap(); // fixed mode: the cap; freespin mode: none, frozen at settlement
  const std::optional<boxpp::Uuid>& depositId = request.deposit_id();  // its reservation becomes the bonus's principal
  if (!inMoneyConfig(cap, moneyConfig))
  {
    return Result<JournalEntrySpec>::fail(notInBonusMoneyConfig());
  }

  const Result<IdempotencyKey> key = asResult(IdempotencyKey::create("wallet:" + request.bonus_id().value() + ":activate"));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }

  const CasinoWallet wallet = walletOf(request.player_id(), moneyConfig, request.bonus_id());
  const std::optional<Account> depositAccount =
    depositId ? std::optional<Account>(playerBonusDepositAccount(request.player_id(), moneyConfig, *depositId)) : std::nullopt;
  const std::vector<JournalEntryLink> links = depositId ? std::vector<JournalEntryLink>{bonusLink(request.bonus_id()), paymentTransactionLink(*depositId)}
                                                        : std::vector<JournalEntryLink>{bonusLink(request.bonus_id())};
  const std::vector<TransferLine> transfers =
    cap ? std::vector<TransferLine>{transfer(wallet.slot_source(), wallet.slot(), one()),
                                    transfer(wallet.slot_source(), wallet.live(), one()),
                                    transfer(wallet.allowance_source(), wallet.allowance(), cap->amount())}
        : std::vector<TransferLine>{transfer(wallet.slot_source(), wallet.slot(), one()), transfer(wallet.slot_source(), wallet.live(), one())};
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::CasinoBonusActivated,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::CasinoBonusActivated,
      .idempotency_key   = *key.value,
      .links             = links,
      .transfers         = transfers,
      .reads             = depositAccount ? walletReads(wallet, {*depositAccount}) : walletReads(wallet),
      .planner_input     = depositId ? depositId->value() : std::string(),
      .close_after       = depositAccount ? std::vector<Account>{*depositAccount} : std::vector<Account>{},
    },
    reservationIntoBonus(wallet, depositAccount));
}

} // namespace ledger::operations::casino
