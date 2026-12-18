#pragma once

// The ledger's business logic: every operation the service can do, one entry point.
//
// The spec generates LedgerServiceBase (generated/cpp/service/LedgerService/LedgerServiceBase.hpp):
// the declared resources (the `public` and `admin` HTTP servers, the `ledger` and `ledger_replica`
// PostgreSQL pools, the `payments` RabbitMQ connection), the typed settings (LedgerSettings) and the
// routes. This class derives from it and holds the ledger (the engine of src/storage/engine/, its chart and
// its storages) as members, built in its constructor from the settings main() validated. A handler (src/<Endpoint>.cpp) gets it as its
// first parameter, `LedgerService& service`, calls one method and answers the result: no engine, no
// SQL, no logic there.
//
// Every posting endpoint takes a list and answers 207 with one Receipt per item
// (`return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::casinoBetPlaced));`): each
// operation is a method taking one validated request and answering its Receipt, posted or refused
// (Unavailable too, when the database failed it; never a 5xx for one item). The reads answer a
// boxpp::ServiceResult (NotFound: nothing has the id; Unavailable: the database is down or busy, or holds a
// row the API can't show), the RabbitMQ events a ServiceResult<EntryPosted> (Unavailable is requeued, a
// refusal nacked), the reconciliation a ServiceResult<void>.
//
// Each operation is defined in its own file, src/service/<Operation>.cpp, named after the method
// (DepositApproved.cpp); LedgerService.cpp holds the lifetime and what the operations share (receipts).

#include "RolledBack.hpp"
#include "generated/cpp/boxpp/StorageError.hpp"
#include "generated/cpp/models/Account.hpp"
#include "generated/cpp/models/HealthResponse.hpp"
#include "generated/cpp/models/JournalEntry.hpp"
#include "generated/cpp/models/PlayerBalances.hpp"
#include "generated/cpp/models/Receipt.hpp"
#include "generated/cpp/models/WithdrawalRevision.hpp"
#include "generated/cpp/models/core/PostingOutcome.hpp"
#include "generated/cpp/models/requests/BalanceAdjusted.hpp"
#include "generated/cpp/models/requests/BalanceOpened.hpp"
#include "generated/cpp/models/requests/CasinoBetPlaced.hpp"
#include "generated/cpp/models/requests/CasinoBonusActivated.hpp"
#include "generated/cpp/models/requests/CasinoBonusSettled.hpp"
#include "generated/cpp/models/requests/CasinoBonusWinHeld.hpp"
#include "generated/cpp/models/requests/CasinoDepositReleased.hpp"
#include "generated/cpp/models/requests/CasinoDepositReserved.hpp"
#include "generated/cpp/models/requests/CasinoRolledBack.hpp"
#include "generated/cpp/models/requests/CasinoWinPaid.hpp"
#include "generated/cpp/models/requests/CompensationPaid.hpp"
#include "generated/cpp/models/requests/CurrencyConverted.hpp"
#include "generated/cpp/models/requests/DebtWrittenOff.hpp"
#include "generated/cpp/models/requests/DepositChargedBack.hpp"
#include "generated/cpp/models/requests/DepositHeld.hpp"
#include "generated/cpp/models/requests/DepositRefunded.hpp"
#include "generated/cpp/models/requests/DepositReleased.hpp"
#include "generated/cpp/models/requests/EntryReversed.hpp"
#include "generated/cpp/models/requests/FundsConfiscated.hpp"
#include "generated/cpp/models/requests/ManagedFlushed.hpp"
#include "generated/cpp/models/requests/ManagedToppedUp.hpp"
#include "generated/cpp/models/requests/P2pTransferred.hpp"
#include "generated/cpp/models/requests/PayrollPaid.hpp"
#include "generated/cpp/models/requests/PokerBoughtIn.hpp"
#include "generated/cpp/models/requests/PokerCashedOut.hpp"
#include "generated/cpp/models/requests/PokerHandNetsSettled.hpp"
#include "generated/cpp/models/requests/PokerRakebackPaid.hpp"
#include "generated/cpp/models/requests/PokerRestored.hpp"
#include "generated/cpp/models/requests/PokerWaitlistReserved.hpp"
#include "generated/cpp/models/requests/PokerWaitlistReturned.hpp"
#include "generated/cpp/models/requests/PromoCredited.hpp"
#include "generated/cpp/models/requests/TournamentBoughtIn.hpp"
#include "generated/cpp/models/requests/TournamentCashedOut.hpp"
#include "generated/cpp/models/requests/TournamentClosed.hpp"
#include "generated/cpp/models/requests/TournamentPrizeAwarded.hpp"
#include "generated/cpp/models/requests/TournamentRefunded.hpp"
#include "generated/cpp/models/requests/WithdrawalRequested.hpp"
#include "generated/cpp/models/requests/WithdrawalReturned.hpp"
#include "generated/cpp/models/requests/WithdrawalWithheld.hpp"
#include "generated/cpp/models/rmq/DepositApproved.hpp"
#include "generated/cpp/models/rmq/EntryPosted.hpp"
#include "generated/cpp/models/rmq/WithdrawalPaid.hpp"
#include "generated/cpp/models/settings/LedgerSettings.hpp"
#include "generated/cpp/models/storage/AccountData.hpp"
#include "generated/cpp/models/storage/JournalEntryData.hpp"
#include "generated/cpp/service/LedgerService/LedgerServiceBase.hpp"
#include "logic/core/Catalog.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/Result.hpp"
#include "storage/engine/Ledger.hpp"
#include "storage/engine/Storage.hpp"

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResult.hpp>

class LedgerService final : public LedgerServiceBase
{
public:
  // Builds the chart, the storages over the `ledger` and `ledger_replica` pools (a connection is
  // borrowed per call, once start() connected them) and the engine, posting as "ledger_service".
  explicit LedgerService(const LedgerSettings& settings) noexcept;

  // --- Batches -----------------------------------------------------------------------------------

  // What an empty item of a batch answers (boxpp::eachOf, which posts every item of a batch on its
  // own through the operation's method; the handler answers the list as 207 Multi-Status): refused as
  // Invalid.
  Receipt emptyItemAnswer() noexcept;

  // --- Health and reads --------------------------------------------------------------------------

  // The service is up.
  boxpp::ServiceResult<HealthResponse> getHealth() noexcept;
  // Every account the player has, with its balance.
  boxpp::ServiceResult<PlayerBalances> getPlayerBalances(const ledger_api::PlayerId& player) noexcept;
  // The journal entry of the player's latest withdrawal request, absent if none (HANDOVER, D-R4).
  boxpp::ServiceResult<WithdrawalRevision> getPlayerWithdrawalRevision(const ledger_api::PlayerId& player) noexcept;
  // One journal entry as stored, its transfers and postings naming accounts by what they are;
  // NotFound when there is none.
  boxpp::ServiceResult<std::optional<JournalEntry>> getJournalEntry(const ledger_api::JournalEntryId& id) noexcept;

  // --- Casino ------------------------------------------------------------------------------------

  Receipt casinoBetPlaced(const CasinoBetPlaced& request) noexcept;
  Receipt casinoBonusActivated(const CasinoBonusActivated& request) noexcept;
  Receipt casinoBonusSettled(const CasinoBonusSettled& request) noexcept;
  Receipt casinoBonusWinHeld(const CasinoBonusWinHeld& request) noexcept;
  Receipt casinoDepositReleased(const CasinoDepositReleased& request) noexcept;
  Receipt casinoDepositReserved(const CasinoDepositReserved& request) noexcept;
  // The callbacks it names are read first (their journal entries, found by the callback id link):
  // one not posted is PreconditionFailed, a database that can't be read Unavailable.
  Receipt casinoRolledBack(const CasinoRolledBack& request) noexcept;
  Receipt casinoWinPaid(const CasinoWinPaid& request) noexcept;

  // --- Poker -------------------------------------------------------------------------------------

  Receipt pokerBoughtIn(const PokerBoughtIn& request) noexcept;
  Receipt pokerCashedOut(const PokerCashedOut& request) noexcept;
  Receipt pokerHandNetsSettled(const PokerHandNetsSettled& request) noexcept;
  Receipt pokerRakebackPaid(const PokerRakebackPaid& request) noexcept;
  Receipt pokerRestored(const PokerRestored& request) noexcept;
  Receipt pokerWaitlistReserved(const PokerWaitlistReserved& request) noexcept;
  Receipt pokerWaitlistReturned(const PokerWaitlistReturned& request) noexcept;

  // --- Payments ----------------------------------------------------------------------------------

  Receipt debtWrittenOff(const DebtWrittenOff& request) noexcept;
  Receipt depositApproved(const DepositApproved& request) noexcept;
  Receipt depositChargedBack(const DepositChargedBack& request) noexcept;
  Receipt depositHeld(const DepositHeld& request) noexcept;
  Receipt depositRefunded(const DepositRefunded& request) noexcept;
  Receipt depositReleased(const DepositReleased& request) noexcept;
  Receipt fundsConfiscated(const FundsConfiscated& request) noexcept;
  Receipt withdrawalPaid(const WithdrawalPaid& request) noexcept;
  Receipt withdrawalRequested(const WithdrawalRequested& request) noexcept;
  Receipt withdrawalReturned(const WithdrawalReturned& request) noexcept;
  Receipt getWithdrawalWithheld(const WithdrawalWithheld& request) noexcept;
  // The RabbitMQ twins of depositApproved / withdrawalPaid: the same operation and idempotency key,
  // answered as the EntryPosted to publish.
  boxpp::ServiceResult<EntryPosted> depositApprovedEvent(const DepositApproved& event) noexcept;
  boxpp::ServiceResult<EntryPosted> withdrawalPaidEvent(const WithdrawalPaid& event) noexcept;

  // --- Everything else --------------------------------------------------------------------------

  Receipt balanceAdjusted(const BalanceAdjusted& request) noexcept;
  Receipt balanceOpened(const BalanceOpened& request) noexcept;
  Receipt compensationPaid(const CompensationPaid& request) noexcept;
  Receipt currencyConverted(const CurrencyConverted& request) noexcept;
  // The mirror image of a journal entry: at most once per journal entry, never of a reversal.
  Receipt entryReversed(const EntryReversed& request) noexcept;
  Receipt managedFlushed(const ManagedFlushed& request) noexcept;
  Receipt managedToppedUp(const ManagedToppedUp& request) noexcept;
  Receipt p2pTransferred(const P2pTransferred& request) noexcept;
  Receipt payrollPaid(const PayrollPaid& request) noexcept;
  Receipt promoCredited(const PromoCredited& request) noexcept;
  Receipt tournamentBoughtIn(const TournamentBoughtIn& request) noexcept;
  Receipt tournamentCashedOut(const TournamentCashedOut& request) noexcept;
  Receipt tournamentClosed(const TournamentClosed& request) noexcept;
  Receipt tournamentPrizeAwarded(const TournamentPrizeAwarded& request) noexcept;
  Receipt tournamentRefunded(const TournamentRefunded& request) noexcept;

  // --- The chron job -----------------------------------------------------------------------------

  // Re-checks the ledger's invariants from each account's last verified checkpoint; a violation is
  // logged, never "fixed", and fails the run, as a database that can't be read does.
  boxpp::ServiceResult<void> reconcile() noexcept;

  // --- The operations' journal entries (pure: the validated request in, the entry out) ---
  /// Stakes come back to where they came from; wins go back to the aggregator. Taking back more than
  /// available holds makes the rest a debt (player_debt), as today's balance could go negative. With a
  /// bonus: on a live bonus everything is mirrored (a held win already spent is refused:
  /// InsufficientFunds); once it settled, the deposit comes back free, the part a stake took from held
  /// winnings is paid within the allowance (the rest forfeited) after a completion and forfeited after
  /// a cancel, and a win is taken back from the forfeit after a cancel (refused after a completion: it
  /// was paid out).
  /// What the handler looked up before posting: `legs`, of every target (getLegs), and
  /// `targetEntries`, the targets' entries (each is rolled back at most once).
  static ledger::Result<ledger::JournalEntrySpec>
  planCasinoRolledBack(const CasinoRolledBack& request, const std::vector<RolledBack>& legs, const std::vector<ledger::JournalEntryId>& targetEntries) noexcept;
  /// The journal entry of a CasinoBetPlaced (CasinoBetPlaced.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planCasinoBetPlaced(const CasinoBetPlaced& request) noexcept;
  /// The journal entry of a CasinoBonusActivated (CasinoBonusActivated.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planCasinoBonusActivated(const CasinoBonusActivated& request) noexcept;
  /// The journal entry of a CasinoBonusSettled (CasinoBonusSettled.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planCasinoBonusSettled(const CasinoBonusSettled& request) noexcept;
  /// The journal entry of a CasinoBonusWinHeld (CasinoBonusWinHeld.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planCasinoBonusWinHeld(const CasinoBonusWinHeld& request) noexcept;
  /// The journal entry of a CasinoDepositReleased (CasinoDepositReleased.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planCasinoDepositReleased(const CasinoDepositReleased& request) noexcept;
  /// The journal entry of a CasinoDepositReserved (CasinoDepositReserved.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planCasinoDepositReserved(const CasinoDepositReserved& request) noexcept;
  /// The journal entry of a CasinoWinPaid (CasinoWinPaid.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planCasinoWinPaid(const CasinoWinPaid& request) noexcept;
  /// The journal entry of a BalanceAdjusted (BalanceAdjusted.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planBalanceAdjusted(const BalanceAdjusted& request) noexcept;
  /// The journal entry of a BalanceOpened (BalanceOpened.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planBalanceOpened(const BalanceOpened& request) noexcept;
  /// The journal entry of a CompensationPaid (CompensationPaid.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planCompensationPaid(const CompensationPaid& request) noexcept;
  /// The journal entry of a CurrencyConverted (CurrencyConverted.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planCurrencyConverted(const CurrencyConverted& request) noexcept;
  /// The journal entry of a ManagedFlushed (ManagedFlushed.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planManagedFlushed(const ManagedFlushed& request) noexcept;
  /// The journal entry of a ManagedToppedUp (ManagedToppedUp.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planManagedToppedUp(const ManagedToppedUp& request) noexcept;
  /// The journal entry of a P2pTransferred (P2pTransferred.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planP2pTransferred(const P2pTransferred& request) noexcept;
  /// The journal entry of a PayrollPaid (PayrollPaid.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planPayrollPaid(const PayrollPaid& request) noexcept;
  /// The journal entry of a PromoCredited (PromoCredited.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planPromoCredited(const PromoCredited& request) noexcept;
  /// The journal entry of a TournamentBoughtIn (TournamentBoughtIn.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planTournamentBoughtIn(const TournamentBoughtIn& request) noexcept;
  /// The journal entry of a TournamentCashedOut (TournamentCashedOut.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planTournamentCashedOut(const TournamentCashedOut& request) noexcept;
  /// The journal entry of a TournamentClosed (TournamentClosed.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planTournamentClosed(const TournamentClosed& request) noexcept;
  /// The journal entry of a TournamentPrizeAwarded (TournamentPrizeAwarded.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planTournamentPrizeAwarded(const TournamentPrizeAwarded& request) noexcept;
  /// The journal entry of a TournamentRefunded (TournamentRefunded.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planTournamentRefunded(const TournamentRefunded& request) noexcept;
  /// The journal entry of a DebtWrittenOff (DebtWrittenOff.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planDebtWrittenOff(const DebtWrittenOff& request) noexcept;
  /// The journal entry of a DepositApproved (DepositApproved.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planDepositApproved(const DepositApproved& request) noexcept;
  /// The journal entry of a DepositChargedBack (DepositChargedBack.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planDepositChargedBack(const DepositChargedBack& request) noexcept;
  /// The journal entry of a DepositHeld (DepositHeld.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planDepositHeld(const DepositHeld& request) noexcept;
  /// The journal entry of a DepositRefunded (DepositRefunded.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planDepositRefunded(const DepositRefunded& request) noexcept;
  /// The journal entry of a DepositReleased (DepositReleased.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planDepositReleased(const DepositReleased& request) noexcept;
  /// The journal entry of a FundsConfiscated (FundsConfiscated.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planFundsConfiscated(const FundsConfiscated& request) noexcept;
  /// The journal entry of a WithdrawalPaid (WithdrawalPaid.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planWithdrawalPaid(const WithdrawalPaid& request) noexcept;
  /// The journal entry of a WithdrawalRequested (WithdrawalRequested.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planWithdrawalRequested(const WithdrawalRequested& request) noexcept;
  /// The journal entry of a WithdrawalReturned (WithdrawalReturned.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planWithdrawalReturned(const WithdrawalReturned& request) noexcept;
  /// The journal entry of a WithdrawalWithheld (WithdrawalWithheld.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planWithdrawalWithheld(const WithdrawalWithheld& request) noexcept;
  /// The journal entry of a PokerBoughtIn (PokerBoughtIn.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planPokerBoughtIn(const PokerBoughtIn& request) noexcept;
  /// The journal entry of a PokerCashedOut (PokerCashedOut.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planPokerCashedOut(const PokerCashedOut& request) noexcept;
  /// The journal entry of a PokerHandNetsSettled (PokerHandNetsSettled.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planPokerHandNetsSettled(const PokerHandNetsSettled& request) noexcept;
  /// The journal entry of a PokerRakebackPaid (PokerRakebackPaid.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planPokerRakebackPaid(const PokerRakebackPaid& request) noexcept;
  /// The journal entry of a PokerRestored (PokerRestored.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planPokerRestored(const PokerRestored& request) noexcept;
  /// The journal entry of a PokerWaitlistReserved (PokerWaitlistReserved.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planPokerWaitlistReserved(const PokerWaitlistReserved& request) noexcept;
  /// The journal entry of a PokerWaitlistReturned (PokerWaitlistReturned.cpp; pure).
  static ledger::Result<ledger::JournalEntrySpec> planPokerWaitlistReturned(const PokerWaitlistReturned& request) noexcept;

protected:
  // Checks the chart, and refuses (false) when the database's catalog tables differ from it.
  bool onInit() noexcept override;
  // Nothing to stop: the base stops the transports, then the pools.
  void onShutdown() noexcept override;

private:
  // The engine.
  ledger::Ledger& getEngine() noexcept;
  // An account by its row id (the journal names accounts by id), committed data.
  boxpp::StorageResult<std::optional<AccountData>> getStoredAccount(const ledger::AccountId& id) noexcept;
  // Every account the transfers of a stored journal entry (`named` in the words) name by row id,
  // read into `accounts`. Why the entry can't be shown, or nullopt.
  std::optional<std::string>
  getReadTransferAccounts(const JournalEntryData& stored, const std::string& named, std::map<ledger::AccountId, Account>& accounts) noexcept;
  // An account by its row id, for a rollback's legs: nullopt when it isn't stored or can't be read.
  // The first read that failed is kept in `firstReadFailure`.
  std::optional<Account> getAccountForLegs(const ledger::AccountId& id, std::optional<std::string>& firstReadFailure) noexcept;

  // An operation's journal entry, posted, as its Receipt; an operation's refusal is Invalid.
  Receipt getReceiptOfPosting(const ledger::Result<ledger::JournalEntrySpec>& spec) noexcept;
  // A posting's outcome as one item's Receipt: Posted with the balances it left, AlreadyPosted with
  // the first journal entry, NothingToPost, or the refusal with its words. RetryTransaction (only
  // postInTransaction answers it) means the database stayed busy: Unavailable.
  static Receipt getReceipt(const PostingOutcome& outcome) noexcept;
  // An item refused before posting (Invalid, PreconditionFailed, Unavailable).
  static Receipt refusedReceipt(ledger::PostingResult result, const std::string& why) noexcept;
  // A posting's outcome as a RabbitMQ answer: the EntryPosted to publish; Unavailable (requeued:
  // postings are idempotent) or a refusal (nacked: it needs a person, not a retry loop), logged.
  static boxpp::ServiceResult<EntryPosted> getEntryPosted(const PostingOutcome& outcome, const std::string& idempotencyKey) noexcept;
  // The words of a posting's refusal, or "" when it wasn't refused.
  static std::string getRefusalText(const PostingOutcome& outcome) noexcept;
  // A storage failure in words, for a log line or an answer: "<type>: <message>".
  static std::string getStorageErrorText(const boxpp::StorageError& failure) noexcept;
  // A stored row the API can't show, logged; the words of the answer.
  static std::string logCorrupt(const std::string& what) noexcept;

  // The chart (src/logic/operations/chart/), checked against the database by onInit().
  std::shared_ptr<const ledger::Catalog> catalog_;
  // The `ledger` database behind the engine's storage interface, and the `ledger_replica` database
  // (what reconciliation reads).
  std::shared_ptr<ledger::Storage> storage_;
  std::shared_ptr<ledger::Storage> replica_;
  // The engine over storage_.
  ledger::Ledger ledger_;
  // The highest journal entry id a clean reconciliation checked; 0 until one has.
  std::atomic<std::uint64_t> verifiedThrough_{0};
};
