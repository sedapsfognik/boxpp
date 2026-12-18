#include "CasinoRolledBackValidator.hpp"
#include "RolledBackValidator.hpp"
#include "generated/cpp/models/core/RolledBack.hpp"
#include "generated/cpp/models/storage/AccountDataValidator.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/CheckedArithmetic.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/casino/CasinoRounds.hpp"
#include "logic/operations/casino/CasinoWallets.hpp"
#include "logic/operations/casino/RollbackLegs.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "service/LedgerService.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace
{

// The journal entry a casino callback posted, among the journal entries linked to its id: the one
// keyed by the callback (a rollback links its targets too); nullptr when none is.
const JournalEntryData* getCallbackJournalEntry(const std::vector<JournalEntryData>& linked, const std::string& callbackId) noexcept
{
  const std::string key = "casino:" + callbackId;
  for (const JournalEntryData& getJournalEntry : linked)
  {
    if (journalEntry.idempotency_key() && getJournalEntry.idempotency_key()->value() == key)
    {
      return &getJournalEntry;
    }
  }

  return nullptr;
}
} // namespace

Receipt LedgerService::casinoRolledBack(const CasinoRolledBack& request) noexcept
{
  // The legs of the callbacks it names, and their journal entries: the rollback acts on each once.
  std::vector<RolledBack> legs;
  std::vector<ledger::JournalEntryId> journalEntries;
  for (const ledger::ExternalRefId& callbackId : request.target_tx_ids())
  {
    const boxpp::StorageResult<std::vector<JournalEntryData>> journalEntriesByLink =
      getEngine().getJournalEntriesByLink(ledger::operations::getAggregatorTxLink(callbackId));

    const std::vector<JournalEntryData>* const linked = boxpp::valueOf(journalEntriesByLink);
    if (!linked)
    {
      return refusedReceipt(ledger::PostingResult::Unavailable, getStorageErrorText(boxpp::errorOf(journalEntriesByLink)));
    }

    const JournalEntryData* const callbackJournalEntry = getCallbackJournalEntry(*linked, callbackId.value());
    if (!callbackJournalEntry)
    {
      return refusedReceipt(ledger::PostingResult::PreconditionFailed, "rollback target not posted: " + callbackId.value());
    }

    // The first account read that failed inside getLegs, which asks for the accounts it needs.
    std::optional<std::string> firstReadFailure;

    const std::vector<RolledBack> callbackLegs = ledger::operations::casino::getLegs(*callbackJournalEntry,
                                                                                     [this, &firstReadFailure](const ledger::AccountId& accountId) noexcept
                                                                                     {
                                                                                       return getAccountForLegs(accountId, firstReadFailure);
                                                                                     });

    if (firstReadFailure)
    {
      return refusedReceipt(ledger::PostingResult::Unavailable, *firstReadFailure);
    }

    legs.insert(legs.end(), callbackLegs.begin(), callbackLegs.end());
    journalEntries.push_back(callbackJournalEntry->id());
  }

  return getReceiptOfPosting(planCasinoRolledBack(request, legs, journalEntries));
}

std::optional<Account> LedgerService::getAccountForLegs(const ledger::AccountId& id, std::optional<std::string>& firstReadFailure) noexcept
{
  const boxpp::StorageResult<std::optional<AccountData>> storedAccount = getStoredAccount(id);
  const std::optional<AccountData>* const account                      = boxpp::valueOf(storedAccount);
  if (!account)
  {
    if (!firstReadFailure)
    {
      firstReadFailure = getStorageErrorText(boxpp::errorOf(storedAccount));
    }

    return std::nullopt;
  }

  return *account ? std::optional<Account>(AccountDataValidator::toAccount(**account)) : std::nullopt;
}

namespace ledger::operations::casino
{

namespace
{

// The first player-side account type of `sums` a rollback can't return: a stake comes back to
// available, the bonus's deposit or held winnings (or the forfeit); a win goes back from available,
// held winnings or the forfeit.
std::optional<AccountType> getUnknownLeg(const std::map<AccountType, Cents>& sums, const bool stakes) noexcept
{
  for (const std::pair<const AccountType, Cents>& sum : sums)
  {
    const AccountType type = sum.first;

    const bool known = type == AccountType::PlayerAvailable || type == AccountType::HouseBonusForfeit || type == AccountType::PlayerBonusWinnings ||
                       (stakes && type == AccountType::PlayerBonusDeposit);

    if (!known)
    {
      return type;
    }
  }

  return std::nullopt;
}

Cents sumOf(const std::map<AccountType, Cents>& sums, const AccountType type) noexcept
{
  const auto it = sums.find(type);
  return it == sums.end() ? asCents(0) : it->second;
}

// The amounts of the legs on one side, as positive sums per player-side account type: the stakes
// (money that left the player, `stakes`) or the wins. nullopt when a sum doesn't fit a Cents.
std::optional<std::map<AccountType, Cents>> getLegSums(const std::vector<RolledBack>& legs, const bool stakes) noexcept
{
  std::map<AccountType, Cents> sums;
  for (const RolledBack& leg : legs)
  {
    const Cents toPlayer = asCents(leg.to_player());
    if ((toPlayer < 0) != stakes)
    {
      continue;
    }

    const std::optional<Cents> size = stakes ? checked::neg(toPlayer) : std::optional<Cents>(toPlayer);
    Cents& sum                      = sums.try_emplace(leg.type_id(), asCents(0)).first->second;
    const std::optional<Cents> next = size ? checked::add(sum, *size) : std::nullopt;
    if (!next)
    {
      return std::nullopt;
    }

    sum = *next;
  }

  return sums;
}

// The planner input of a rollback: every leg's account type and amount to the player, in order.
std::string getLegsPlannerInput(const std::vector<RolledBack>& legs) noexcept
{
  std::string plannerInput;
  for (const RolledBack& leg : legs)
  {
    plannerInput += std::to_string(ledger_api::toInt(leg.type_id())) + ":" + leg.to_player().toString() + ";";
  }

  return plannerInput;
}

// The round's links, and one to each target callback other than the rollback's own.
std::vector<JournalEntryLink> rollbackLinks(const CasinoRound& round, const CasinoRolledBack& request) noexcept
{
  std::vector<JournalEntryLink> roundLinks = getRoundLinks(round);
  for (const ExternalRefId& target : request.target_tx_ids())
  {
    if (target == round.aggregator_tx_id())
    {
      continue;
    }

    roundLinks.push_back(getAggregatorTxLink(target));
  }

  return roundLinks;
}

// The rollback on the locked balances: stakes come back and wins go back, as rolledBack
// (CasinoOperations.hpp) describes.
Plan rollBack(const BalanceView& balances,
              const std::map<AccountType, Cents>& stakes,
              const std::map<AccountType, Cents>& wins,
              const std::optional<CasinoWallet>& wallet,
              const Account& availableAccount,
              const Account& debtAccount,
              const Account& clearingAccount,
              const Account& forfeitAccount) noexcept
{
  for (const std::optional<AccountType>& unknown : {getUnknownLeg(stakes, true), getUnknownLeg(wins, false)})
  {
    if (unknown)
    {
      return rejected("a target moved money this rollback can't return (account type " + ledger_api::toStringStd(*unknown) + "): reverse it instead");
    }
  }

  const Cents depositStakes = sumOf(stakes, AccountType::PlayerBonusDeposit);
  const Cents heldStakes    = sumOf(stakes, AccountType::PlayerBonusWinnings);
  const Cents heldWins      = sumOf(wins, AccountType::PlayerBonusWinnings);
  const bool walletLegs     = depositStakes + heldStakes + heldWins > 0;
  if (walletLegs && !wallet)
  {
    return rejected("the targets belong to a casino bonus: name it");
  }

  const CasinoBonusState state = wallet ? getBonusState(balances, *wallet) : CasinoBonusState::NotActive;
  if (walletLegs && state == CasinoBonusState::NotActive)
  {
    return rejected("the bonus is not active");
  }

  if (heldWins > 0 && state == CasinoBonusState::Completed)
  {
    return rejected("the win was settled with a completed bonus: needs review");
  }

  const bool active = state == CasinoBonusState::Active;

  // Once the bonus settled, its principal comes back free, and what stakes took from held winnings
  // is paid within the allowance after a completion (the rest forfeited).
  const Cents paid =
    wallet && heldStakes > 0 && state == CasinoBonusState::Completed ? std::min(heldStakes, balances.getBalance(wallet->allowance())) : asCents(0);

  const Cents toAvailable =
    asCents(sumOf(stakes, AccountType::PlayerAvailable) - sumOf(wins, AccountType::PlayerAvailable) + (active ? 0 : depositStakes + paid));

  const Cents owed  = toAvailable < 0 ? asCents(-toAvailable) : asCents(0);
  const Cents taken = std::min(owed, std::max(asCents(0), balances.getBalance(availableAccount)));
  // A wallet's transfer without a wallet: its amounts are 0.
  const Result<std::optional<TransferLine>> none = Result<std::optional<TransferLine>>::of(std::nullopt);
  return moves({
    wallet && active ? transferIfAny(clearingAccount, wallet->restricted(), depositStakes) : none,
    wallet && active ? transferIfAny(clearingAccount, wallet->winnings(), heldStakes) : none,
    wallet ? transferIfAny(wallet->allowance(), wallet->allowance_source(), paid) : none,
    transferIfAny(clearingAccount, forfeitAccount, active ? asCents(0) : asCents(heldStakes - paid)),
    wallet ? transferIfAny(active ? wallet->winnings() : forfeitAccount, clearingAccount, heldWins) : none,
    transferIfAny(forfeitAccount, clearingAccount, sumOf(wins, AccountType::HouseBonusForfeit)),
    transferIfAny(clearingAccount, availableAccount, std::max(asCents(0), toAvailable)),
    transferIfAny(availableAccount, clearingAccount, taken), // what available holds of a debt; the rest becomes player_debt
    transferIfAny(debtAccount, clearingAccount, asCents(owed - taken)),
  });
}

// The planner of a rollback; legs whose amounts don't fit a Cents (`stakes` or `wins` nullopt)
// refuse it.
Planner rollBackOnLockedBalances(const std::optional<std::map<AccountType, Cents>>& stakes,
                                 const std::optional<std::map<AccountType, Cents>>& wins,
                                 const std::optional<CasinoWallet>& wallet,
                                 const Account& availableAccount,
                                 const Account& debtAccount,
                                 const Account& clearingAccount,
                                 const Account& forfeitAccount) noexcept
{
  return [stakes, wins, wallet, availableAccount, debtAccount, clearingAccount, forfeitAccount](const BalanceView& balances) noexcept
  {
    if (!stakes || !wins)
    {
      return rejected("the targets' amounts overflow");
    }

    return rollBack(balances, *stakes, *wins, wallet, availableAccount, debtAccount, clearingAccount, forfeitAccount);
  };
}

} // namespace

} // namespace ledger::operations::casino

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCasinoRolledBack(const CasinoRolledBack& request,
                                                                             const std::vector<RolledBack>& legs,
                                                                             const std::vector<ledger::JournalEntryId>& targetEntries) noexcept
{
  const CasinoRound round                          = CasinoRolledBackValidator::toCasinoRound(request);
  const ledger::Result<ledger::IdempotencyKey> key = ledger::operations::casino::getRoundKey(round);
  if (!key.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig& moneyConfig = request.money_config();
  const Account availableAccount = ledger::operations::getPlayerAvailableAccount(round.player_id(), moneyConfig);
  const Account debtAccount      = ledger::operations::getPlayerDebtAccount(round.player_id(), moneyConfig);
  const Account clearingAccount  = ledger::operations::getCasinoAggregatorClearingAccount(round.aggregator_id(), moneyConfig, round.round_id());
  const Account forfeitAccount   = ledger::operations::getHouseBonusForfeitAccount(moneyConfig, round.player_id());

  // The wallet of the bonus the round names, if it names one.
  const std::optional<CasinoWallet> wallet =
    round.bonus_id() ? std::optional<CasinoWallet>(ledger::operations::casino::getWallet(round.player_id(), moneyConfig, *round.bonus_id())) : std::nullopt;

  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::CasinoRolledBack,
      .operation_version = ledger::chart::version1(),
      .reason_id         = round.reason_id(),
      .idempotency_key   = *key.value,
      .links             = ledger::operations::casino::rollbackLinks(round, request),
      .reads             = wallet ? ledger::operations::casino::getWalletReads(*wallet, {availableAccount, debtAccount, clearingAccount, forfeitAccount})
                                  : std::vector<Account>{availableAccount, debtAccount, clearingAccount, forfeitAccount},
      .planner_input     = ledger::operations::casino::getLegsPlannerInput(legs),
      .acts_on           = targetEntries,
    },
    ledger::operations::casino::rollBackOnLockedBalances(ledger::operations::casino::getLegSums(legs, true),
                                                         ledger::operations::casino::getLegSums(legs, false),
                                                         wallet,
                                                         availableAccount,
                                                         debtAccount,
                                                         clearingAccount,
                                                         forfeitAccount));
}
