#pragma once

// The ledger's business logic: every operation the service can do, one entry point.
//
// The spec generates LedgerServiceBase (generated/cpp/service/LedgerService/LedgerServiceBase.hpp):
// the declared resources (the `public` and `admin` HTTP servers, the `ledger` and `ledger_replica`
// PostgreSQL pools, the `payments` RabbitMQ connection), the typed settings (LedgerSettings) and the
// routes. This class derives from it and holds the ledger (the engine of src/ledger/, its chart and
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
// The methods are defined by area: LedgerService.cpp (lifetime, health, receipts),
// LedgerServiceReads.cpp, LedgerServiceCasino.cpp, LedgerServicePoker.cpp,
// LedgerServicePayments.cpp (deposits, withdrawals and their RabbitMQ events), LedgerServiceOther.cpp
// (balances, tournaments, transfers, reversals), LedgerServiceReconcile.cpp (the chron job).

#include "generated/cpp/boxpp/StorageFailure.hpp"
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
#include "ledger/core/Catalog.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/Result.hpp"
#include "ledger/engine/Ledger.hpp"
#include "ledger/engine/Storage.hpp"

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

  // --- Batches (LedgerService.cpp) ---------------------------------------------------------------

  // What an empty item of a batch answers (boxpp::eachOf, which posts every item of a batch on its
  // own through the operation's method; the handler answers the list as 207 Multi-Status): refused as
  // Invalid.
  Receipt emptyItemAnswer() noexcept;

  // --- Health and reads (LedgerService.cpp, LedgerServiceReads.cpp) ------------------------------

  // The service is up.
  boxpp::ServiceResult<HealthResponse> health() noexcept;
  // Every account the player has, with its balance.
  boxpp::ServiceResult<PlayerBalances> playerBalances(const ledger_api::PlayerId& player) noexcept;
  // The journal entry of the player's latest withdrawal request, absent if none (HANDOVER, D-R4).
  boxpp::ServiceResult<WithdrawalRevision> playerWithdrawalRevision(const ledger_api::PlayerId& player) noexcept;
  // One journal entry as stored, its transfers and postings naming accounts by what they are;
  // NotFound when there is none.
  boxpp::ServiceResult<JournalEntry> journalEntry(const ledger_api::JournalEntryId& id) noexcept;

  // --- Casino (LedgerServiceCasino.cpp) ----------------------------------------------------------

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

  // --- Poker (LedgerServicePoker.cpp) ------------------------------------------------------------

  Receipt pokerBoughtIn(const PokerBoughtIn& request) noexcept;
  Receipt pokerCashedOut(const PokerCashedOut& request) noexcept;
  Receipt pokerHandNetsSettled(const PokerHandNetsSettled& request) noexcept;
  Receipt pokerRakebackPaid(const PokerRakebackPaid& request) noexcept;
  Receipt pokerRestored(const PokerRestored& request) noexcept;
  Receipt pokerWaitlistReserved(const PokerWaitlistReserved& request) noexcept;
  Receipt pokerWaitlistReturned(const PokerWaitlistReturned& request) noexcept;

  // --- Payments (LedgerServicePayments.cpp) ------------------------------------------------------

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
  Receipt withdrawalWithheld(const WithdrawalWithheld& request) noexcept;
  // The RabbitMQ twins of depositApproved / withdrawalPaid: the same operation and idempotency key,
  // answered as the EntryPosted to publish.
  boxpp::ServiceResult<EntryPosted> depositApprovedEvent(const DepositApproved& event) noexcept;
  boxpp::ServiceResult<EntryPosted> withdrawalPaidEvent(const WithdrawalPaid& event) noexcept;

  // --- Everything else (LedgerServiceOther.cpp) -------------------------------------------------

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

  // --- The chron job (LedgerServiceReconcile.cpp) ------------------------------------------------

  // Re-checks the ledger's invariants from each account's last verified checkpoint; a violation is
  // logged, never "fixed", and fails the run, as a database that can't be read does.
  boxpp::ServiceResult<void> reconcile() noexcept;

protected:
  // Checks the chart, and refuses (false) when the database's catalog tables differ from it.
  bool onInit() noexcept override;
  // Nothing to stop: the base stops the transports, then the pools.
  void onShutdown() noexcept override;

private:
  // The engine.
  ledger::Ledger& engine() noexcept;
  // An account by its row id (the journal names accounts by id), committed data.
  boxpp::StorageResult<std::optional<AccountData>> storedAccount(const ledger::AccountId& id) noexcept;
  // Every account the transfers of a stored journal entry (`named` in the words) name by row id,
  // read into `accounts`. Why the entry can't be shown, or nullopt.
  std::optional<std::string>
  readTransferAccounts(const JournalEntryData& stored, const std::string& named, std::map<ledger::AccountId, Account>& accounts) noexcept;
  // An account by its row id, for a rollback's legs: nullopt when it isn't stored or can't be read.
  // The first read that failed is kept in `firstReadFailure`.
  std::optional<Account> accountForLegs(const ledger::AccountId& id, std::optional<std::string>& firstReadFailure) noexcept;

  // An operation's journal entry, posted, as its Receipt; an operation's refusal is Invalid.
  Receipt receiptOfPosting(const ledger::Result<ledger::JournalEntrySpec>& spec) noexcept;
  // A posting's outcome as one item's Receipt: Posted with the balances it left, AlreadyPosted with
  // the first journal entry, NothingToPost, or the refusal with its words. RetryTransaction (only
  // postInTransaction answers it) means the database stayed busy: Unavailable.
  static Receipt receiptOf(const PostingOutcome& outcome) noexcept;
  // An item refused before posting (Invalid, PreconditionFailed, Unavailable).
  static Receipt refusedReceipt(ledger::PostingResult result, const std::string& why) noexcept;
  // A posting's outcome as a RabbitMQ answer: the EntryPosted to publish; Unavailable (requeued:
  // postings are idempotent) or a refusal (nacked: it needs a person, not a retry loop), logged.
  static boxpp::ServiceResult<EntryPosted> entryPostedOf(const PostingOutcome& outcome, const std::string& idempotencyKey) noexcept;
  // The words of a posting's refusal, or "" when it wasn't refused.
  static std::string refusalText(const PostingOutcome& outcome) noexcept;
  // A storage failure in words, for a log line or an answer: "<fault>: <message>".
  static std::string storageFailureText(const boxpp::StorageFailure& failure) noexcept;

  // The chart (src/ledger/operations/chart/), checked against the database by onInit().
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
