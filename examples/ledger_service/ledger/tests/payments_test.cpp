#include "ledger/templates/payments.h"
#include "test_support.h"

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates::payments;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

AccountKey key(AccountTypeId t, OwnerId p = 1, std::string ref = {})
{
  return playerKey(t, p, kEur, std::move(ref));
}
AccountKey clearing(const std::string& pp = "payplace")
{
  return houseKey(acct::ProviderClearing, kEur, pp);
}

DepositArgs deposit(Amount amount, const std::string& uuid = "dep-1")
{
  DepositArgs a;
  a.player          = 1;
  a.unit            = kEur;
  a.provider        = "payplace";
  a.amount          = amount;
  a.transactionUuid = uuid;
  a.stateRowId      = "777";
  return a;
}

WithdrawalArgs withdrawal(Amount amount, const std::string& uuid = "wd-1")
{
  WithdrawalArgs a;
  a.player          = 1;
  a.unit            = kEur;
  a.provider        = "payplace";
  a.amount          = amount;
  a.transactionUuid = uuid;
  return a;
}

} // namespace

TEST(Payments, DepositCreditsAvailableAndLinksTheTransaction)
{
  MemoryLedger m;
  auto out = m.ledger.post(depositApprove(test::meta(), deposit(100)));
  ASSERT_EQ(out.result, PostResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.ledger.balanceOf(clearing()), -100);
  auto entries = m.ledger.entriesByLink(Link{ link::PaymentTransaction, "dep-1" });
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].idempotencyKey, "dep-1:deposit_approved");
  EXPECT_EQ(m.ledger.entriesByLink(Link{ link::PaymentTransactionState, "777" }).size(), 1u);

  // A repeated webhook can never post twice.
  EXPECT_EQ(m.ledger.post(depositApprove(test::meta(), deposit(100))).result, PostResult::AlreadyPosted);
  EXPECT_EQ(m.available(1), 100);
}

TEST(Payments, DepositAbsorbedFeeGoesToPspExpense)
{
  MemoryLedger m;
  auto a             = deposit(100);
  a.houseAbsorbedFee = 3;
  ASSERT_EQ(m.ledger.post(depositApprove(test::meta(), a)).result, PostResult::Posted);
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HousePspFeeExpense, kEur, "payplace")), -3);
  EXPECT_EQ(m.ledger.balanceOf(clearing()), -97) << "the provider owes us 97";
}

TEST(Payments, ChargebackTurnsIntoDebtAndDepositsRepayItFirst)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(depositApprove(test::meta(), deposit(100))).result, PostResult::Posted);
  // Player spends 70 elsewhere (P2P to player 2), keeps 30.
  ASSERT_EQ(m.ledger.post(templates::promo::p2pTransfer(test::meta(), 1, 2, kEur, 70, "p2p")).result, PostResult::Posted);

  ChargebackArgs cb{ 1, kEur, "payplace", 100, "dep-1", "chargeback" };
  auto out = m.ledger.post(chargeback(test::meta(), cb));
  ASSERT_EQ(out.result, PostResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 0) << "what the player had is taken back";
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerReceivable)), -70) << "the rest is debt";
  EXPECT_EQ(m.ledger.balanceOf(clearing()), 0);

  // Next deposit of 50 repays 50 of the debt, nothing reaches available.
  ASSERT_EQ(m.ledger.post(depositApprove(test::meta(), deposit(50, "dep-2"))).result, PostResult::Posted);
  EXPECT_EQ(m.available(1), 0);
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerReceivable)), -20);

  // Deposit of 30: 20 repays the rest, 10 is available.
  auto last = m.ledger.post(depositApprove(test::meta(), deposit(30, "dep-3")));
  ASSERT_EQ(last.result, PostResult::Posted);
  EXPECT_EQ(m.available(1), 10);
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerReceivable)), 0);
  ASSERT_EQ(last.transfers.size(), 2u);
  EXPECT_EQ(last.transfers[0].to, key(acct::PlayerReceivable)) << "repayment comes straight from the provider";
  EXPECT_EQ(last.transfers[0].from, clearing());
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Payments, DebtWriteOff)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(chargeback(test::meta(), { 1, kEur, "payplace", 40, "dep-x", "cb" })).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerReceivable)), -40);
  EXPECT_EQ(m.ledger.post(debtWriteOff(test::meta(), 1, kEur, "wo-1")).result, PostResult::Invalid) << "needs actor";
  ASSERT_EQ(m.ledger.post(debtWriteOff(test::staff(), 1, kEur, "wo-1")).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerReceivable)), 0);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseBadDebtExpense, kEur)), -40);
  EXPECT_EQ(m.ledger.post(debtWriteOff(test::staff(), 1, kEur, "wo-2")).result, PostResult::PreconditionFailed);
}

TEST(Payments, HeldDepositReleasedRepaysDebtAndClosesTheHold)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(chargeback(test::meta(), { 1, kEur, "payplace", 15, "old", "cb" })).result, PostResult::Posted);
  auto a  = deposit(100, "dep-h");
  a.state = "held";
  ASSERT_EQ(m.ledger.post(depositHold(test::meta(), a)).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerDepositHold, 1, "dep-h")), 100);
  EXPECT_EQ(m.available(1), 0);

  a.state = "prm_approved";
  ASSERT_EQ(m.ledger.post(depositHoldRelease(test::meta(), a)).result, PostResult::Posted);
  EXPECT_EQ(m.available(1), 85);
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerReceivable)), 0);
  EXPECT_FALSE(m.ledger.account(key(acct::PlayerDepositHold, 1, "dep-h"))->open);
}

TEST(Payments, HeldDepositRefundedToPayer)
{
  MemoryLedger m;
  auto a  = deposit(100, "dep-r");
  a.state = "held";
  ASSERT_EQ(m.ledger.post(depositHold(test::meta(), a)).result, PostResult::Posted);
  a.state = "prm_refunded";
  ASSERT_EQ(m.ledger.post(depositHoldRefund(test::meta(), a)).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(clearing()), 0);
  EXPECT_EQ(m.available(1), 0);
  a.state = "prm_refunded_again";
  EXPECT_EQ(m.ledger.post(depositHoldRefund(test::meta(), a)).result, PostResult::PreconditionFailed);
}

TEST(Payments, WithdrawalLifecycle)
{
  MemoryLedger m;
  m.fund(1, 500);
  ASSERT_EQ(m.ledger.post(withdrawalRequest(test::meta(), withdrawal(200))).result, PostResult::Posted);
  EXPECT_EQ(m.available(1), 300);
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerPendingWithdrawal)), 200);

  // The provider's success webhook: fee to the house, tax to the authority, rest to the provider.
  auto paid       = withdrawal(200);
  paid.feeToHouse = 5;
  paid.tax        = 15;
  paid.taxCountry = "BR";
  ASSERT_EQ(m.ledger.post(withdrawalPaid(test::meta(), paid)).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerPendingWithdrawal)), 0);
  EXPECT_EQ(m.ledger.balanceOf(clearing()), 180);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseFeeIncome, kEur, "0")), 5);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::TaxPayable, kEur, "BR")), 15);

  // Can't pay out more than is pending.
  EXPECT_EQ(m.ledger.post(withdrawalPaid(test::meta(), withdrawal(10, "wd-2"))).result, PostResult::InsufficientFunds);
}

TEST(Payments, WithdrawalCancelAndPrmDecline)
{
  MemoryLedger m;
  m.fund(1, 500);
  ASSERT_EQ(m.ledger.post(withdrawalRequest(test::meta(), withdrawal(100, "a"))).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalRequest(test::meta(), withdrawal(150, "b"))).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalReturn(test::meta(), withdrawal(100, "a"))).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalWithhold(test::meta(), withdrawal(150, "b"))).result, PostResult::Posted);
  EXPECT_EQ(m.available(1), 350);
  EXPECT_EQ(m.ledger.balanceOf(key(acct::PlayerWithheld, 1, "b")), 150) << "still the player's, not playable";

  // Confiscation is a separate reason, from the withheld bucket.
  EXPECT_EQ(m.ledger.post(confiscate(test::meta(), key(acct::PlayerWithheld, 1, "b"), 150, "c")).result, PostResult::Invalid) << "needs actor";
  ASSERT_EQ(m.ledger.post(confiscate(test::staff(), key(acct::PlayerWithheld, 1, "b"), 150, "c")).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseConfiscation, kEur)), 150);
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Payments, NetDepositIsDepositsMinusWithdrawals)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(depositApprove(test::meta(), deposit(100, "d1"))).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalRequest(test::meta(), withdrawal(50, "w1"))).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalPaid(test::meta(), withdrawal(50, "w1"))).result, PostResult::Posted);
  // provider_clearing per player isn't a thing; net deposit comes from the player's transfers with
  // the provider: here simply −clearing balance for a single-player ledger.
  EXPECT_EQ(-m.ledger.balanceOf(clearing()), 50);
}
