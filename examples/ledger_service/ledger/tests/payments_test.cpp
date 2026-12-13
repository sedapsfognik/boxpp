#include "ledger/templates/payments.h"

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
#include "test_support.h"

#include <optional>
#include <string>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

// The transaction uuids of the tests' payments.
const std::string kDep1 = "00000000-0000-4000-8000-000000000001";
const std::string kDep2 = "00000000-0000-4000-8000-000000000002";
const std::string kDep3 = "00000000-0000-4000-8000-000000000003";
const std::string kDepX = "00000000-0000-4000-8000-000000000004";
const std::string kOld  = "00000000-0000-4000-8000-000000000005";
const std::string kDepH = "00000000-0000-4000-8000-000000000006";
const std::string kDepR = "00000000-0000-4000-8000-000000000007";
const std::string kWd1  = "00000000-0000-4000-8000-000000000011";
const std::string kWd2  = "00000000-0000-4000-8000-000000000012";
const std::string kWdA  = "00000000-0000-4000-8000-000000000013";
const std::string kWdB  = "00000000-0000-4000-8000-000000000014";
const std::string kD1   = "00000000-0000-4000-8000-000000000021";
const std::string kW1   = "00000000-0000-4000-8000-000000000022";

// The provider of every payment here, PayplaceCard (19): its name is its clearing account's ref.
const std::string kProvider = "PayplaceCard";

AccountKey key(AccountType t, OwnerId p = 1, std::string ref = {})
{
  return playerKey(t, p, kEur, std::move(ref));
}

AccountKey clearing(const std::string& pp = kProvider)
{
  return houseKey(AccountType::ProviderClearing, kEur, pp);
}

ledger::Funds eur(const Amount amount)
{
  return ledger::Funds{
    .unit   = kEur,
    .amount = amount,
  };
}

// EUR real money (money_type 1, currency 978) as a request's Funds.
std::string eurJson(const Amount amount)
{
  return R"({"money_type_id":1,"currency_id":978,"amount":)" + std::to_string(amount) + "}";
}

// A payment's fields (Payment) for player 1 and PayplaceCard: its funds and transaction, then
// `more` (",\"field\":…").
std::string paymentJson(const Amount amount, const std::string& uuid, const std::string& more = {})
{
  return R"({"player_id":1,"funds":)" + eurJson(amount) + R"(,"provider":19,"transaction_id":")" + uuid + R"(")" + more + "}";
}

// A held deposit's fields (PaymentHold) in EUR, then `more`.
std::string holdJson(const std::string& uuid, const std::string& more = {})
{
  return R"({"player_id":1,"money_config":{"money_type_id":1,"currency_id":978},"provider":19,"transaction_id":")" + uuid + R"(")" + more + "}";
}

// What the platform adds to a deposit entry: its state row 777, the state in the key (empty: the
// operation's own) and the fee the house absorbs.
deposit::Extras depositExtras(const std::string& state = {}, const std::optional<ledger::Funds>& houseAbsorbedFee = std::nullopt)
{
  return deposit::Extras{
    .stateRowId       = "777",
    .state            = state,
    .houseAbsorbedFee = houseAbsorbedFee,
  };
}

DepositApproved approvedOf(const Amount amount, const std::string& uuid = kDep1)
{
  return test::request<DepositApprovedValidator>(paymentJson(amount, uuid));
}

DepositHeld heldOf(const Amount amount, const std::string& uuid)
{
  return test::request<DepositHeldValidator>(paymentJson(amount, uuid));
}

WithdrawalRequested requestedOf(const Amount amount, const std::string& uuid = kWd1)
{
  return test::request<WithdrawalRequestedValidator>(paymentJson(amount, uuid));
}

WithdrawalPaid paidOf(const Amount amount, const std::string& uuid, const std::string& more = {})
{
  return test::request<WithdrawalPaidValidator>(paymentJson(amount, uuid, more));
}

DepositChargedBack chargebackOf(const Amount amount, const std::string& uuid, const std::string& status)
{
  return test::request<DepositChargedBackValidator>(paymentJson(amount, uuid, R"(,"provider_status":")" + status + R"(")"));
}

// The house forgives player 1's EUR debt, by staff.
DebtWrittenOff writeOffOf(const std::string& idempotencyKey)
{
  return test::request<DebtWrittenOffValidator>(R"({"player_id":1,"idempotency_key":")" + idempotencyKey +
                                                R"(","money_config":{"money_type_id":1,"currency_id":978},"actor":"admin:7","comment":"support ticket 42"})");
}

} // namespace

TEST(Payments, DepositCreditsAvailableAndLinksTheTransaction)
{
  MemoryLedger m;
  auto out = m.ledger.post(deposit::approved(test::meta(), approvedOf(100), depositExtras()));
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.balance(clearing()), -100);
  auto entries = m.entriesByLink(Link{LinkType::PaymentTransaction, kDep1});
  ASSERT_EQ(entries.size(), 1u);
  const auto first = test::itemAt(entries, 0);
  ASSERT_TRUE(first);
  EXPECT_EQ(test::plain(first->idempotency_key()), kDep1 + ":deposit_approved");
  EXPECT_EQ(m.entriesByLink(Link{LinkType::PaymentTransactionState, "777"}).size(), 1u);

  // A repeated webhook can never post twice.
  EXPECT_EQ(m.ledger.post(deposit::approved(test::meta(), approvedOf(100), depositExtras())).result, PostingResult::AlreadyPosted);
  EXPECT_EQ(m.available(1), 100);
}

TEST(Payments, DepositAbsorbedFeeGoesToPspExpense)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::approved(test::meta(), approvedOf(100), depositExtras("deposit_approved", eur(3)))).result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.balance(houseKey(AccountType::HousePspFeeExpense, kEur, kProvider)), -3);
  EXPECT_EQ(m.balance(clearing()), -97) << "the provider owes us 97";
}

TEST(Payments, ChargebackTurnsIntoDebtAndDepositsRepayItFirst)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::approved(test::meta(), approvedOf(100), depositExtras())).result, PostingResult::Posted);
  // Player spends 70 elsewhere (P2P to player 2), keeps 30.
  ASSERT_EQ(m.ledger
              .post(templates::p2p::transferred(
                test::meta(),
                test::request<P2pTransferredValidator>(R"({"from_player_id":1,"to_player_id":2,"funds":)" + eurJson(70) + R"(,"idempotency_key":"p2p"})")))
              .result,
            PostingResult::Posted);

  const auto out = m.ledger.post(deposit::chargedBack(test::meta(), chargebackOf(100, kDep1, "chargeback")));
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 0) << "what the player had is taken back";
  EXPECT_EQ(m.balance(key(AccountType::PlayerDebt)), -70) << "the rest is debt";
  EXPECT_EQ(m.balance(clearing()), 0);

  // Next deposit of 50 repays 50 of the debt, nothing reaches available.
  ASSERT_EQ(m.ledger.post(deposit::approved(test::meta(), approvedOf(50, kDep2), depositExtras())).result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 0);
  EXPECT_EQ(m.balance(key(AccountType::PlayerDebt)), -20);

  // Deposit of 30: 20 repays the rest, 10 is available.
  auto last = m.ledger.post(deposit::approved(test::meta(), approvedOf(30, kDep3), depositExtras()));
  ASSERT_EQ(last.result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 10);
  EXPECT_EQ(m.balance(key(AccountType::PlayerDebt)), 0);
  ASSERT_EQ(last.transfers.size(), 2u);
  const auto repaid = test::itemAt(last.transfers, 0);
  EXPECT_EQ(repaid.to, key(AccountType::PlayerDebt)) << "repayment comes straight from the provider";
  EXPECT_EQ(repaid.from, clearing());
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Payments, DebtWriteOff)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::chargedBack(test::meta(), chargebackOf(40, kDepX, "cb"))).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(key(AccountType::PlayerDebt)), -40);
  EXPECT_EQ(m.ledger.post(debt::writtenOff(test::meta(), writeOffOf("wo-1"))).result, PostingResult::Invalid) << "needs actor";
  ASSERT_EQ(m.ledger.post(debt::writtenOff(test::staff(), writeOffOf("wo-1"))).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(key(AccountType::PlayerDebt)), 0);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBadDebtExpense, kEur)), -40);
  EXPECT_EQ(m.ledger.post(debt::writtenOff(test::staff(), writeOffOf("wo-2"))).result, PostingResult::PreconditionFailed);
}

TEST(Payments, HeldDepositReleasedRepaysDebtAndClosesTheHold)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::chargedBack(test::meta(), chargebackOf(15, kOld, "cb"))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(deposit::held(test::meta(), heldOf(100, kDepH), depositExtras("held"))).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(key(AccountType::PlayerDepositHold, 1, kDepH)), 100);
  EXPECT_EQ(m.available(1), 0);

  ASSERT_EQ(m.ledger.post(deposit::released(test::meta(), test::request<DepositReleasedValidator>(holdJson(kDepH)), depositExtras("prm_approved"))).result,
            PostingResult::Posted);
  EXPECT_EQ(m.available(1), 85);
  EXPECT_EQ(m.balance(key(AccountType::PlayerDebt)), 0);
  EXPECT_EQ(test::statusOf(m.account(key(AccountType::PlayerDepositHold, 1, kDepH))), AccountStatus::Closed);
}

TEST(Payments, HeldDepositRefundedToPayer)
{
  MemoryLedger m;
  // reason: DepositRefundedByPrmPersonMismatch (80)
  const auto refund = test::request<DepositRefundedValidator>(holdJson(kDepR, R"(,"reason_id":80)"));
  ASSERT_EQ(m.ledger.post(deposit::held(test::meta(), heldOf(100, kDepR), depositExtras("held"))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(deposit::refunded(test::meta(), refund, depositExtras("prm_refunded"))).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(clearing()), 0);
  EXPECT_EQ(m.available(1), 0);
  EXPECT_EQ(m.ledger.post(deposit::refunded(test::meta(), refund, depositExtras("prm_refunded_again"))).result, PostingResult::PreconditionFailed);
}

TEST(Payments, WithdrawalLifecycle)
{
  MemoryLedger m;
  m.fund(1, 500);
  ASSERT_EQ(m.ledger.post(withdrawal::requested(test::meta(), requestedOf(200))).result, PostingResult::Posted);
  EXPECT_EQ(m.available(1), 300);
  EXPECT_EQ(m.balance(key(AccountType::PlayerPendingWithdrawal)), 200);

  // The provider's success webhook: fee to the house, tax to the authority, rest to the provider.
  const withdrawal::Extras tax{
    .tax        = eur(15),
    .taxCountry = "BR",
  };
  ASSERT_EQ(m.ledger.post(withdrawal::paid(test::meta(), paidOf(200, kWd1, R"(,"fee_to_house":)" + eurJson(5)), tax)).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(key(AccountType::PlayerPendingWithdrawal)), 0);
  EXPECT_EQ(m.balance(clearing()), 180);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseFeeIncome, kEur, "0")), 5);
  EXPECT_EQ(m.balance(houseKey(AccountType::TaxPayable, kEur, "BR")), 15);

  // Can't pay out more than is pending.
  EXPECT_EQ(m.ledger.post(withdrawal::paid(test::meta(), paidOf(10, kWd2))).result, PostingResult::InsufficientFunds);
}

TEST(Payments, WithdrawalCancelAndPrmDecline)
{
  MemoryLedger m;
  m.fund(1, 500);
  ASSERT_EQ(m.ledger.post(withdrawal::requested(test::meta(), requestedOf(100, kWdA))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawal::requested(test::meta(), requestedOf(150, kWdB))).result, PostingResult::Posted);
  // reasons: WithdrawalCancelByPlayer (9), WithdrawalDeclineByPrm (8)
  ASSERT_EQ(m.ledger.post(withdrawal::returned(test::meta(), test::request<WithdrawalReturnedValidator>(paymentJson(100, kWdA, R"(,"reason_id":9)")))).result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawal::withheld(test::meta(), test::request<WithdrawalWithheldValidator>(paymentJson(150, kWdB, R"(,"reason_id":8)")))).result,
            PostingResult::Posted);
  EXPECT_EQ(m.available(1), 350);
  EXPECT_EQ(m.balance(key(AccountType::PlayerWithheld, 1, kWdB)), 150) << "still the player's, not playable";

  // Confiscation is a separate reason, from the withheld bucket (from: Withheld, 3).
  const auto confiscation =
    test::request<FundsConfiscatedValidator>(R"({"player_id":1,"idempotency_key":"c","funds":)" + eurJson(150) + R"(,"from":3,"transaction_id":")" + kWdB +
                                             R"(","actor":"admin:7","comment":"support ticket 42"})");
  EXPECT_EQ(m.ledger.post(funds::confiscated(test::meta(), confiscation)).result, PostingResult::Invalid) << "needs actor";
  ASSERT_EQ(m.ledger.post(funds::confiscated(test::staff(), confiscation)).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseConfiscation, kEur)), 150);
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Payments, NetDepositIsDepositsMinusWithdrawals)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::approved(test::meta(), approvedOf(100, kD1), depositExtras())).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawal::requested(test::meta(), requestedOf(50, kW1))).result, PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawal::paid(test::meta(), paidOf(50, kW1))).result, PostingResult::Posted);
  // provider_clearing per player isn't a thing; net deposit comes from the player's transfers with
  // the provider: here simply −clearing balance for a single-player ledger.
  EXPECT_EQ(-m.balance(clearing()), 50);
}
