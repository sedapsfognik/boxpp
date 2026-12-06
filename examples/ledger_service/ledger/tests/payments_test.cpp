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

AccountKey key(AccountType t, OwnerId p = 1, std::string ref = {})
{
  return playerKey(t, p, kEur, std::move(ref));
}
AccountKey clearing(const std::string& pp = "payplace")
{
  return houseKey(AccountType::ProviderClearing, kEur, pp);
}

Funds eur(const Amount amount)
{
  return Funds{
    .unit   = kEur,
    .amount = amount,
  };
}

DepositArgs deposit(const Amount amount,
                    const std::string& uuid                      = "dep-1",
                    const std::string& state                     = "deposit_approved",
                    const std::optional<Funds>& houseAbsorbedFee = std::nullopt)
{
  return DepositArgs{
    .player           = 1,
    .funds            = eur(amount),
    .provider         = "payplace",
    .transactionUuid  = uuid,
    .stateRowId       = "777",
    .state            = state,
    .houseAbsorbedFee = houseAbsorbedFee,
  };
}

WithdrawalArgs withdrawal(const Amount amount, const std::string& uuid = "wd-1")
{
  return WithdrawalArgs{
    .player          = 1,
    .funds           = eur(amount),
    .provider        = "payplace",
    .transactionUuid = uuid,
  };
}

ChargebackArgs chargebackOf(const Amount amount, const std::string& uuid, const std::string& status)
{
  return ChargebackArgs{
    .player          = 1,
    .funds           = eur(amount),
    .provider        = "payplace",
    .transactionUuid = uuid,
    .providerStatus  = status,
  };
}

} // namespace

TEST(Payments, DepositCreditsAvailableAndLinksTheTransaction)
{
  MemoryLedger m;
  auto out = m.ledger.post(depositApprove(test::meta(), deposit(100)));
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.balance(clearing()), -100);
  auto entries = m.entriesByLink(Link{LinkType::PaymentTransaction, "dep-1"});
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].idempotencyKey, "dep-1:deposit_approved");
  EXPECT_EQ(m.entriesByLink(Link{LinkType::PaymentTransactionState, "777"}).size(), 1u);

  // A repeated webhook can never post twice.
  EXPECT_EQ(m.ledger.post(depositApprove(test::meta(), deposit(100))).result, PostingResult::AlreadyPosted);
  EXPECT_EQ(m.available(1), 100);
}

TEST(Payments, DepositAbsorbedFeeGoesToPspExpense)
{
  MemoryLedger m;
  const auto a = deposit(100, "dep-1", "deposit_approved", eur(3));
  ASSERT_EQ(m.ledger.post(depositApprove(test::meta(), a)).result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.balance(houseKey(AccountType::HousePspFeeExpense, kEur, "payplace")), -3);
  EXPECT_EQ(m.balance(clearing()), -97) << "the provider owes us 97";
}

TEST(Payments, ChargebackTurnsIntoDebtAndDepositsRepayItFirst)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(depositApprove(test::meta(), deposit(100))).result, PostingResult::Posted);
  // Player spends 70 elsewhere (P2P to player 2), keeps 30.
  ASSERT_EQ(m.ledger
              .post(templates::promo::p2pTransfer(test::meta(),
                                                  1,
                                                  2,
                                                  Funds{
                                                    .unit   = kEur,
                                                    .amount = 70,
                                                  },
                                                  "p2p"))
              .result,
            PostingResult::Posted);

  const auto out = m.ledger.post(chargeback(test::meta(), chargebackOf(100, "dep-1", "chargeback")));
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 0) << "what the player had is taken back";
  EXPECT_EQ(m.balance(key(AccountType::PlayerReceivable)), -70) << "the rest is debt";
  EXPECT_EQ(m.balance(clearing()), 0);

  // Next deposit of 50 repays 50 of the debt, nothing reaches available.
  ASSERT_EQ(m.ledger.post(depositApprove(test::meta(), deposit(50, "dep-2"))).result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 0);
  EXPECT_EQ(m.balance(key(AccountType::PlayerReceivable)), -20);

  // Deposit of 30: 20 repays the rest, 10 is available.
  auto last = m.ledger.post(depositApprove(test::meta(), deposit(30, "dep-3")));
  ASSERT_EQ(last.result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 10);
  EXPECT_EQ(m.balance(key(AccountType::PlayerReceivable)), 0);
  ASSERT_EQ(last.transfers.size(), 2u);
  EXPECT_EQ(last.transfers[0].to, key(AccountType::PlayerReceivable)) << "repayment comes straight from the provider";
  EXPECT_EQ(last.transfers[0].from, clearing());
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Payments, DebtWriteOff)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(chargeback(test::meta(), chargebackOf(40, "dep-x", "cb"))).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(key(AccountType::PlayerReceivable)), -40);
  EXPECT_EQ(m.ledger.post(debtWriteOff(test::meta(), 1, kEur, "wo-1")).result, PostingResult::Invalid) << "needs actor";
  ASSERT_EQ(m.ledger.post(debtWriteOff(test::staff(), 1, kEur, "wo-1")).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(key(AccountType::PlayerReceivable)), 0);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBadDebtExpense, kEur)), -40);
  EXPECT_EQ(m.ledger.post(debtWriteOff(test::staff(), 1, kEur, "wo-2")).result, PostingResult::PreconditionFailed);
}

TEST(Payments, HeldDepositReleasedRepaysDebtAndClosesTheHold)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(chargeback(test::meta(), chargebackOf(15, "old", "cb"))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(depositHold(test::meta(), deposit(100, "dep-h", "held"))).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(key(AccountType::PlayerDepositHold, 1, "dep-h")), 100);
  EXPECT_EQ(m.available(1), 0);

  ASSERT_EQ(m.ledger.post(depositHoldRelease(test::meta(), deposit(100, "dep-h", "prm_approved"))).result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 85);
  EXPECT_EQ(m.balance(key(AccountType::PlayerReceivable)), 0);
  EXPECT_FALSE(m.account(key(AccountType::PlayerDepositHold, 1, "dep-h"))->open);
}

TEST(Payments, HeldDepositRefundedToPayer)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(depositHold(test::meta(), deposit(100, "dep-r", "held"))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(depositHoldRefund(test::meta(), deposit(100, "dep-r", "prm_refunded"))).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(clearing()), 0);
  EXPECT_EQ(m.available(1), 0);
  EXPECT_EQ(m.ledger.post(depositHoldRefund(test::meta(), deposit(100, "dep-r", "prm_refunded_again"))).result, PostingResult::PreconditionFailed);
}

TEST(Payments, WithdrawalLifecycle)
{
  MemoryLedger m;
  m.fund(1, 500);
  ASSERT_EQ(m.ledger.post(withdrawalRequest(test::meta(), withdrawal(200))).result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 300);
  EXPECT_EQ(m.balance(key(AccountType::PlayerPendingWithdrawal)), 200);

  // The provider's success webhook: fee to the house, tax to the authority, rest to the provider.
  const WithdrawalArgs paid{
    .player          = 1,
    .funds           = eur(200),
    .provider        = "payplace",
    .transactionUuid = "wd-1",
    .feeToHouse      = eur(5),
    .tax             = eur(15),
    .taxCountry      = "BR",
  };
  ASSERT_EQ(m.ledger.post(withdrawalPaid(test::meta(), paid)).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(key(AccountType::PlayerPendingWithdrawal)), 0);
  EXPECT_EQ(m.balance(clearing()), 180);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseFeeIncome, kEur, "0")), 5);
  EXPECT_EQ(m.balance(houseKey(AccountType::TaxPayable, kEur, "BR")), 15);

  // Can't pay out more than is pending.
  EXPECT_EQ(m.ledger.post(withdrawalPaid(test::meta(), withdrawal(10, "wd-2"))).result, PostingResult::InsufficientFunds);
}

TEST(Payments, WithdrawalCancelAndPrmDecline)
{
  MemoryLedger m;
  m.fund(1, 500);
  ASSERT_EQ(m.ledger.post(withdrawalRequest(test::meta(), withdrawal(100, "a"))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalRequest(test::meta(), withdrawal(150, "b"))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalReturn(test::meta(), withdrawal(100, "a"))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalWithhold(test::meta(), withdrawal(150, "b"))).result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 350);
  EXPECT_EQ(m.balance(key(AccountType::PlayerWithheld, 1, "b")), 150) << "still the player's, not playable";

  // Confiscation is a separate reason, from the withheld bucket.
  EXPECT_EQ(m.ledger
              .post(confiscate(test::meta(),
                               key(AccountType::PlayerWithheld, 1, "b"),
                               Funds{
                                 .unit   = key(AccountType::PlayerWithheld, 1, "b").unit,
                                 .amount = 150,
                               },
                               "c"))
              .result,
            PostingResult::Invalid)
    << "needs actor";
  ASSERT_EQ(m.ledger
              .post(confiscate(test::staff(),
                               key(AccountType::PlayerWithheld, 1, "b"),
                               Funds{
                                 .unit   = key(AccountType::PlayerWithheld, 1, "b").unit,
                                 .amount = 150,
                               },
                               "c"))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseConfiscation, kEur)), 150);
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Payments, NetDepositIsDepositsMinusWithdrawals)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(depositApprove(test::meta(), deposit(100, "d1"))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalRequest(test::meta(), withdrawal(50, "w1"))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawalPaid(test::meta(), withdrawal(50, "w1"))).result, PostingResult::Posted);
  // provider_clearing per player isn't a thing; net deposit comes from the player's transfers with
  // the provider: here simply −clearing balance for a single-player ledger.
  EXPECT_EQ(-m.balance(clearing()), 50);
}
