#include "DebtWrittenOffValidator.hpp"
#include "DepositApprovedValidator.hpp"
#include "DepositChargedBackValidator.hpp"
#include "DepositHeldValidator.hpp"
#include "DepositRefundedValidator.hpp"
#include "DepositReleasedValidator.hpp"
#include "FundsConfiscatedValidator.hpp"
#include "P2pTransferredValidator.hpp"
#include "WithdrawalPaidValidator.hpp"
#include "WithdrawalRequestedValidator.hpp"
#include "WithdrawalReturnedValidator.hpp"
#include "WithdrawalWithheldValidator.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/types/CountryCode.hpp"
#include "generated/cpp/types/ExternalRefId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Shards.hpp"
#include "logic/operations/chart/ShardCount.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"
#include "service/reconcile/IsClean.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/RequestJson.hpp"
#include "support/TestAccess.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestMoney.hpp"
#include "support/TestValues.hpp"

#include <cstdint>
#include <optional>
#include <set>
#include <string>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::operations;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

// The transaction uuids of the tests' payments.
const std::string kDeposit1            = test::uuid(1);
const std::string kDeposit2            = test::uuid(2);
const std::string kDeposit3            = test::uuid(3);
const std::string kChargedBackDeposit  = test::uuid(4);
const std::string kOldDeposit          = test::uuid(5);
const std::string kHeldDeposit         = test::uuid(6);
const std::string kRefundedDeposit     = test::uuid(7);
const std::string kWithdrawal1         = test::uuid(11);
const std::string kWithdrawal2         = test::uuid(12);
const std::string kCancelledWithdrawal = test::uuid(13);
const std::string kWithheldWithdrawal  = test::uuid(14);
const std::string kNetDeposit          = test::uuid(21);
const std::string kNetWithdrawal       = test::uuid(22);

// The provider of every payment here, PayplaceCard (19): its name and a shard are its clearing accounts' refs.
const PspId kProvider = PspId::PayplaceCard;

// The player of every payment here.
const PlayerId kPlayer = test::strong<PlayerId>(1);

// A payment's transaction, as the account builders and links take it.
boxpp::Uuid getTransaction(const std::string& uuid) noexcept
{
  return test::strong<boxpp::Uuid>(uuid);
}

// The provider's clearing balance: the sum of its shards.
std::int64_t clearingBalance(const MemoryLedger& memoryLedger) noexcept
{
  std::int64_t sum = 0;
  for (const Account& shardAccount : test::pspClearingAccounts(kProvider))
  {
    sum += memoryLedger.getBalance(shardAccount).value();
  }

  return sum;
}

// The clearing account payment `uuid` books to: its transaction's shard.
Account clearingAccountOf(const std::string& uuid) noexcept
{
  return getPspClearingAccount(kProvider, kEur, getTransaction(uuid));
}

Account debtAccount() noexcept
{
  return getPlayerDebtAccount(kPlayer, kEur);
}

Account pendingAccount() noexcept
{
  return getPlayerPendingWithdrawalAccount(kPlayer, kEur);
}

// EUR real money as a request's Funds.
std::string eurJson(const std::int64_t amount) noexcept
{
  return test::fundsJson(kEur, amount);
}

// A payment's fields (Payment) for player 1 and PayplaceCard: its funds and transaction, then
// `more` (",\"field\":…").
std::string paymentJson(const std::int64_t amount, const std::string& uuid, const std::string& more = {}) noexcept
{
  return R"({"player_id":1,"funds":)" + eurJson(amount) + R"(,"provider":19,"transaction_id":")" + uuid + R"(")" + more + "}";
}

// A held deposit's fields (PaymentHold) in EUR, then `more`.
std::string holdJson(const std::string& uuid, const std::string& more = {}) noexcept
{
  return R"({"player_id":1,"money_config":)" + test::moneyJson(kEur) + R"(,"provider":19,"transaction_id":")" + uuid + R"(")" + more + "}";
}

// The platform's state row 777, as a payment request carries it.
const std::string kStateRow = R"(,"state_row_id":"777")";

DepositApproved approvedOf(const std::int64_t amount, const std::string& uuid = kDeposit1, const std::string& more = {}) noexcept
{
  return test::request<DepositApprovedValidator>(paymentJson(amount, uuid, more));
}

DepositHeld heldOf(const std::int64_t amount, const std::string& uuid) noexcept
{
  return test::request<DepositHeldValidator>(paymentJson(amount, uuid));
}

WithdrawalRequested requestedOf(const std::int64_t amount, const std::string& uuid = kWithdrawal1) noexcept
{
  return test::request<WithdrawalRequestedValidator>(paymentJson(amount, uuid));
}

WithdrawalPaid paidOf(const std::int64_t amount, const std::string& uuid, const std::string& more = {}) noexcept
{
  return test::request<WithdrawalPaidValidator>(paymentJson(amount, uuid, more));
}

DepositChargedBack chargebackOf(const std::int64_t amount, const std::string& uuid, const std::string& status) noexcept
{
  return test::request<DepositChargedBackValidator>(paymentJson(amount, uuid, R"(,"provider_status":")" + status + R"(")"));
}

// The house forgives player 1's EUR debt: the request's fields, then who did it and why (`staff`).
std::string writeOffJson(const std::string& getIdempotencyKey, const std::string& staff) noexcept
{
  return R"({"player_id":1,"idempotency_key":")" + idempotencyKey + R"(","money_config":)" + test::moneyJson(kEur) + staff + "}";
}

// Who did a staff operation, and why.
const std::string kStaff = R"(,"actor":"admin:7","comment":"support ticket 42")";

DebtWrittenOff writeOffOf(const std::string& getIdempotencyKey) noexcept
{
  return test::request<DebtWrittenOffValidator>(writeOffJson(idempotencyKey, kStaff));
}

} // namespace

TEST(Payments, DepositCreditsAvailableAndLinksTheTransaction)
{
  MemoryLedger memoryLedger;
  const PostingOutcome approved = memoryLedger.ledger.post(LedgerService::planDepositApproved(approvedOf(100, kDeposit1, kStateRow)));
  ASSERT_EQ(approved.result(), PostingResult::Posted) << test::refusalWords(approved);
  EXPECT_EQ(memoryLedger.available(1), 100);
  EXPECT_EQ(clearingBalance(memoryLedger), -100);
  const std::vector<JournalEntryData> journalEntriesByLink = memoryLedger.getJournalEntriesByLink(getPaymentTransactionLink(getTransaction(kDeposit1)));
  ASSERT_EQ(journalEntriesByLink.size(), 1u);
  const JournalEntryData* const first = test::modelAt(journalEntriesByLink, 0);
  ASSERT_TRUE(first);
  EXPECT_EQ(test::plainValue(first->idempotency_key()), kDeposit1 + ":deposit_approved");
  EXPECT_EQ(memoryLedger.getJournalEntriesByLink(getPaymentTransactionStateLink(test::strong<ledger_api::ExternalRefId>("777"))).size(), 1u);

  // A repeated webhook can never post twice.
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planDepositApproved(approvedOf(100, kDeposit1, kStateRow))).result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(memoryLedger.available(1), 100);
}

TEST(Payments, DepositAbsorbedFeeGoesToPspExpense)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositApproved(approvedOf(100, kDeposit1, R"(,"house_absorbed_fee":)" + eurJson(3)))).result(),
            PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 100);
  EXPECT_EQ(memoryLedger.getBalance(getHousePspFeeExpenseAccount(kEur, kProvider, getTransaction(kDeposit1))), -3);
  EXPECT_EQ(clearingBalance(memoryLedger), -97) << "the provider owes us 97";
}

TEST(Payments, ChargebackTurnsIntoDebtAndDepositsRepayItFirst)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositApproved(approvedOf(100, kDeposit1, kStateRow))).result(), PostingResult::Posted);
  // Player spends 70 elsewhere (P2P to player 2), keeps 30.
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planP2pTransferred(
                test::request<P2pTransferredValidator>(R"({"from_player_id":1,"to_player_id":2,"funds":)" + eurJson(70) + R"(,"idempotency_key":"p2p"})")))
              .result(),
            PostingResult::Posted);

  const PostingOutcome chargedBack = memoryLedger.ledger.post(LedgerService::planDepositChargedBack(chargebackOf(100, kDeposit1, "chargeback")));
  ASSERT_EQ(chargedBack.result(), PostingResult::Posted) << test::refusalWords(chargedBack);
  EXPECT_EQ(memoryLedger.available(1), 0) << "what the player had is taken back";
  EXPECT_EQ(memoryLedger.getBalance(debtAccount()), -70) << "the rest is debt";
  EXPECT_EQ(clearingBalance(memoryLedger), 0);

  // Next deposit of 50 repays 50 of the debt, nothing reaches available.
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositApproved(approvedOf(50, kDeposit2))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 0);
  EXPECT_EQ(memoryLedger.getBalance(debtAccount()), -20);

  // Deposit of 30: 20 repays the rest, 10 is available.
  const PostingOutcome last = memoryLedger.ledger.post(LedgerService::planDepositApproved(approvedOf(30, kDeposit3)));
  ASSERT_EQ(last.result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 10);
  EXPECT_EQ(memoryLedger.getBalance(debtAccount()), 0);
  ASSERT_EQ(last.transfers().size(), 2u);
  const PostedTransfer* const repaid = test::modelAt(last.transfers(), 0);
  ASSERT_TRUE(repaid);
  EXPECT_EQ(repaid->to(), debtAccount()) << "repayment comes straight from the provider";
  EXPECT_EQ(repaid->from(), clearingAccountOf(kDeposit3));
  const ReconcileReport report = memoryLedger.reconcile();
  EXPECT_TRUE(ledger::isClean(report)) << test::findingsText(report);
}

TEST(Payments, DebtWriteOff)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositChargedBack(chargebackOf(40, kChargedBackDeposit, "cb"))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.getBalance(debtAccount()), -40);
  EXPECT_TRUE(test::refused<DebtWrittenOffValidator>(writeOffJson("wo-1", R"(,"comment":"support ticket 42")"))) << "needs actor";
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDebtWrittenOff(writeOffOf("wo-1"))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.getBalance(debtAccount()), 0);
  EXPECT_EQ(memoryLedger.getBalance(getHouseBadDebtExpenseAccount(kEur, kPlayer)), -40);
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planDebtWrittenOff(writeOffOf("wo-2"))).result(), PostingResult::PreconditionFailed);
}

TEST(Payments, HeldDepositReleasedRepaysDebtAndClosesTheHold)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositChargedBack(chargebackOf(15, kOldDeposit, "cb"))).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositHeld(heldOf(100, kHeldDeposit))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.getBalance(getPlayerDepositHoldAccount(kPlayer, kEur, getTransaction(kHeldDeposit))), 100);
  EXPECT_EQ(memoryLedger.available(1), 0);

  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositReleased(test::request<DepositReleasedValidator>(holdJson(kHeldDeposit)))).result(),
            PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 85);
  EXPECT_EQ(memoryLedger.getBalance(debtAccount()), 0);
  EXPECT_EQ(test::getStatusOf(memoryLedger.getAccount(getPlayerDepositHoldAccount(kPlayer, kEur, getTransaction(kHeldDeposit)))), AccountStatus::Closed);
}

TEST(Payments, HeldDepositRefundedToPayer)
{
  MemoryLedger memoryLedger;
  // reason: DepositRefundedByPrmPersonMismatch (80)
  const DepositRefunded refund = test::request<DepositRefundedValidator>(holdJson(kRefundedDeposit, R"(,"reason_id":80)"));
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositHeld(heldOf(100, kRefundedDeposit))).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositRefunded(refund)).result(), PostingResult::Posted);
  EXPECT_EQ(clearingBalance(memoryLedger), 0);
  EXPECT_EQ(memoryLedger.available(1), 0);
  // The same refund again is the same entry; a release after the refund finds nothing held.
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planDepositRefunded(refund)).result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planDepositReleased(test::request<DepositReleasedValidator>(holdJson(kRefundedDeposit)))).result(),
            PostingResult::PreconditionFailed);
}

TEST(Payments, WithdrawalLifecycle)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 500);
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planWithdrawalRequested(requestedOf(200))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 300);
  EXPECT_EQ(memoryLedger.getBalance(pendingAccount()), 200);

  // The provider's success webhook: fee to the house, tax to the authority, rest to the provider.
  const std::string feeAndTax = R"(,"fee_to_house":)" + eurJson(5) + R"(,"tax":)" + eurJson(15) + R"(,"tax_country":"BR")";
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planWithdrawalPaid(paidOf(200, kWithdrawal1, feeAndTax))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.getBalance(pendingAccount()), 0);
  EXPECT_EQ(clearingBalance(memoryLedger), 180);
  EXPECT_EQ(memoryLedger.getBalance(getHouseFeeIncomeAccount(kEur, kPlayer)), 5);
  EXPECT_EQ(memoryLedger.getBalance(getTaxPayableAccount(test::strong<ledger_api::CountryCode>("BR"), kEur, kPlayer)), 15);

  // Can't pay out more than is pending.
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planWithdrawalPaid(paidOf(10, kWithdrawal2))).result(), PostingResult::InsufficientFunds);
}

TEST(Payments, WithdrawalCancelAndPrmDecline)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 500);
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planWithdrawalRequested(requestedOf(100, kCancelledWithdrawal))).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planWithdrawalRequested(requestedOf(150, kWithheldWithdrawal))).result(), PostingResult::Posted);
  // reasons: WithdrawalCancelByPlayer (9), WithdrawalDeclineByPrm (8)
  ASSERT_EQ(
    memoryLedger.ledger
      .post(LedgerService::planWithdrawalReturned(test::request<WithdrawalReturnedValidator>(paymentJson(100, kCancelledWithdrawal, R"(,"reason_id":9)"))))
      .result(),
    PostingResult::Posted);
  ASSERT_EQ(
    memoryLedger.ledger
      .post(LedgerService::planWithdrawalWithheld(test::request<WithdrawalWithheldValidator>(paymentJson(150, kWithheldWithdrawal, R"(,"reason_id":8)"))))
      .result(),
    PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 350);
  EXPECT_EQ(memoryLedger.getBalance(getPlayerWithheldAccount(kPlayer, kEur, getTransaction(kWithheldWithdrawal))), 150) << "still the player's, not playable";

  // Confiscation is a separate reason, from the withheld bucket (from: Withheld, 3).
  const auto confiscationJson = [](const std::string& staff) noexcept
  {
    return R"({"player_id":1,"idempotency_key":"c","funds":)" + eurJson(150) + R"(,"from":3,"transaction_id":")" + kWithheldWithdrawal + R"(")" + staff + "}";
  };

  EXPECT_TRUE(test::refused<FundsConfiscatedValidator>(confiscationJson(R"(,"comment":"support ticket 42")"))) << "needs actor";
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planFundsConfiscated(test::request<FundsConfiscatedValidator>(confiscationJson(kStaff)))).result(),
            PostingResult::Posted);
  EXPECT_EQ(memoryLedger.getBalance(getHouseConfiscationAccount(kEur, kPlayer)), 150);
  EXPECT_TRUE(ledger::isClean(memoryLedger.reconcile()));
}

TEST(Payments, NetDepositIsDepositsMinusWithdrawals)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositApproved(approvedOf(100, kNetDeposit))).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planWithdrawalRequested(requestedOf(50, kNetWithdrawal))).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planWithdrawalPaid(paidOf(50, kNetWithdrawal))).result(), PostingResult::Posted);
  // psp_clearing per player isn't a thing; net deposit comes from the player's transfers with
  // the provider: here simply −clearing balance for a single-player ledger.
  EXPECT_EQ(-clearingBalance(memoryLedger), 50);
}

// A transaction's deposit and its chargeback book to one shard of the provider's clearing account,
// the shard of the transaction's uuid, and leave it where it started.
TEST(Payments, ATransactionStaysOnItsShard)
{
  MemoryLedger memoryLedger;
  const Account shardAccount   = clearingAccountOf(kDeposit1);
  const PostingOutcome deposit = memoryLedger.ledger.post(LedgerService::planDepositApproved(approvedOf(100, kDeposit1)));
  ASSERT_EQ(deposit.result(), PostingResult::Posted);
  const PostedTransfer* const credited = test::modelAt(deposit.transfers(), 0);
  ASSERT_TRUE(credited);
  EXPECT_EQ(credited->from(), shardAccount);
  EXPECT_EQ(memoryLedger.getBalance(shardAccount), -100);

  const PostingOutcome chargeback = memoryLedger.ledger.post(LedgerService::planDepositChargedBack(chargebackOf(100, kDeposit1, "cb-1")));
  ASSERT_EQ(chargeback.result(), PostingResult::Posted);
  const PostedTransfer* const takenBack = test::modelAt(chargeback.transfers(), 0);
  ASSERT_TRUE(takenBack);
  EXPECT_EQ(takenBack->to(), shardAccount);
  EXPECT_EQ(memoryLedger.getBalance(shardAccount), 0);
  EXPECT_EQ(clearingBalance(memoryLedger), 0);
}

// Transactions spread over the provider's shards, and the provider's balance is their sum.
TEST(Payments, PaymentsSpreadOverTheShards)
{
  MemoryLedger memoryLedger;
  std::set<std::string> refs;
  for (std::uint64_t number = 1000; number < 1200; ++number)
  {
    const std::string uuid = test::uuid(number);
    ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planDepositApproved(approvedOf(1, uuid))).result(), PostingResult::Posted);
    refs.insert(clearingAccountOf(uuid).ref().value());
  }

  const std::uint64_t shardsUsed = refs.size();
  EXPECT_GT(shardsUsed, chart::getShardCount(AccountType::PspClearing) / 2) << "200 transactions use most of the 64 shards";
  EXPECT_EQ(clearingBalance(memoryLedger), -200);
}

// The shard comes from the uuid whatever its letter case, so a later event that spells the
// transaction in upper case still finds the deposit's shard.
TEST(Payments, ShardIgnoresTheUuidsCase)
{
  const std::string lower = "0000000a-000b-4000-8000-00000000000c";
  const std::string upper = "0000000A-000B-4000-8000-00000000000C";
  EXPECT_EQ(getShard(getTransaction(lower), 64), getShard(getTransaction(upper), 64));
  EXPECT_EQ(clearingAccountOf(lower), clearingAccountOf(upper));
}
