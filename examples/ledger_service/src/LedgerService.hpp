#pragma once

// The ledger's business logic: every operation the service can do, one entry point.
//
// The spec generates LedgerServiceBase (generated/cpp/service/LedgerService/LedgerServiceBase.hpp):
// the declared resources (the `public` and `admin` HTTP servers, the `ledger` and `ledger_replica`
// PostgreSQL pools, the `payments` RabbitMQ connection), the typed settings (LedgerSettings) and the
// routes. This class derives from it and holds the ledger (the engine of src/ledger/, its chart and
// its storages) as members; main() constructs it. A handler (src/<Endpoint>.cpp) gets it as its
// first parameter, `LedgerService& service`, calls one method and answers the result: no engine, no
// SQL, no logic there.
//
// Every posting endpoint takes a list and answers 207 with one Receipt per item
// (`return Result::multiStatus(service.postEach(items, &LedgerService::casinoBetPlaced));`): each
// operation is a method taking one validated request and answering its Receipt, posted or refused
// (Unavailable too, when the database failed it; never a 5xx for one item). The reads answer a
// boxpp::Outcome (NotFound: nothing has the id; Unavailable: the database is down or busy, or holds a
// row the API can't show), the RabbitMQ events an Outcome<EntryPosted> (Unavailable is requeued, a
// refusal nacked), the reconciliation an Outcome<void>.
//
// The methods are defined by area: LedgerService.cpp (lifetime, health, receipts),
// LedgerServiceReads.cpp, LedgerServiceCasino.cpp, LedgerServicePoker.cpp,
// LedgerServicePayments.cpp (deposits, withdrawals and their RabbitMQ events), LedgerServiceOther.cpp
// (balances, tournaments, transfers, reversals), LedgerServiceReconcile.cpp (the chron job).

#include "generated/cpp/models/Account.hpp"
#include "generated/cpp/models/HealthResponse.hpp"
#include "generated/cpp/models/JournalEntry.hpp"
#include "generated/cpp/models/PlayerBalances.hpp"
#include "generated/cpp/models/Receipt.hpp"
#include "generated/cpp/models/WithdrawalRevision.hpp"
#include "generated/cpp/models/core/PostingOutcome.hpp"
#include "generated/cpp/models/core/StorageFailure.hpp"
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
#include "generated/cpp/models/storage/AccountData.hpp"
#include "generated/cpp/models/storage/JournalEntryData.hpp"
#include "generated/cpp/service/LedgerService/LedgerServiceBase.hpp"
#include "generated/cpp/settings/Settings.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/ReadResult.hpp"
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

#include <boxpp/service/Outcome.hpp>

class LedgerService final : public LedgerServiceBase
{
public:
  explicit LedgerService(Settings::CPtr settings) noexcept;

  // --- Batches (LedgerService.tpp) ---------------------------------------------------------------

  // Posts every item of a batch on its own, in order, through `postItem` (the operation's method):
  // one Receipt each, an empty item refused as Invalid. The handler answers the list as 207
  // Multi-Status (`Result::multiStatus`): each Receipt is its item's status, posted or refused.
  template<typename Model>
  std::vector<Receipt> postEach(const std::vector<std::shared_ptr<Model>>& items, Receipt (LedgerService::*postItem)(const Model& item) noexcept) noexcept;

  // --- Health and reads (LedgerService.cpp, LedgerServiceReads.cpp) ------------------------------

  // The service is up.
  boxpp::Outcome<HealthResponse> health() noexcept;
  // Every account the player has, with its balance.
  boxpp::Outcome<PlayerBalances> playerBalances(const ledger_api::PlayerId& player) noexcept;
  // The journal entry of the player's latest withdrawal request, absent if none (HANDOVER, D-R4).
  boxpp::Outcome<WithdrawalRevision> playerWithdrawalRevision(const ledger_api::PlayerId& player) noexcept;
  // One journal entry as stored, its transfers and postings naming accounts by what they are;
  // NotFound when there is none.
  boxpp::Outcome<JournalEntry> journalEntry(const ledger_api::JournalEntryId& id) noexcept;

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
  boxpp::Outcome<EntryPosted> depositApprovedEvent(const DepositApproved& event) noexcept;
  boxpp::Outcome<EntryPosted> withdrawalPaidEvent(const WithdrawalPaid& event) noexcept;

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
  boxpp::Outcome<void> reconcile() noexcept;

protected:
  // Checks the chart, builds the engine over the `ledger` pool (posting as "ledger_service") and
  // refuses (false) when the database's catalog tables differ from the chart.
  bool onInit() noexcept override;
  // From now on the ledger refuses everything, as before onInit().
  void onShutdown() noexcept override;

private:
  // The engine once onInit() built it; before (and after onShutdown()) a ledger without storage,
  // which refuses every posting (Invalid) and every read (Failed), so nothing here throws.
  ledger::Ledger& engine() noexcept;
  // An account by its row id (the journal names accounts by id), committed data.
  ledger::ReadResult<std::optional<AccountData>> storedAccount(const ledger::AccountId& id) noexcept;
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
  static boxpp::Outcome<EntryPosted> entryPostedOf(const PostingOutcome& outcome, const std::string& idempotencyKey) noexcept;
  // The words of a posting's refusal, or "" when it wasn't refused.
  static std::string refusalText(const PostingOutcome& outcome) noexcept;
  // A storage failure in words, for a log line or an answer: "<fault>: <message>".
  static std::string storageFailureText(const StorageFailure& failure) noexcept;

  // The chart (src/ledger/operations/chart/), checked against the database by onInit().
  std::shared_ptr<const ledger::Catalog> catalog_;
  // What engine() answers until onInit() built the engine, and after onShutdown().
  ledger::Ledger inertLedger_;
  // Built by onInit() (they need the settings, which start() reads just before) and never changed
  // afterwards: the `ledger` database behind the engine's storage interface, the `ledger_replica`
  // database (what reconciliation reads) and the engine over the first.
  std::shared_ptr<ledger::Storage> storage_ = nullptr;
  std::shared_ptr<ledger::Storage> replica_ = nullptr;
  std::unique_ptr<ledger::Ledger> ledger_   = nullptr;
  // Set once onInit() built the members above (published to the handlers' threads), cleared by
  // onShutdown().
  std::atomic<bool> started_{false};
  // The highest journal entry id a clean reconciliation checked; 0 until one has.
  std::atomic<std::uint64_t> verifiedThrough_{0};
};

#include "LedgerService.tpp"
