#include "DebtWrittenOffValidator.hpp"
#include "DepositApprovedValidator.hpp"
#include "DepositChargedBackValidator.hpp"
#include "DepositExtrasValidator.hpp"
#include "DepositHeldValidator.hpp"
#include "DepositRefundedValidator.hpp"
#include "DepositReleasedValidator.hpp"
#include "FundsConfiscatedValidator.hpp"
#include "P2pTransferredValidator.hpp"
#include "WithdrawalExtrasValidator.hpp"
#include "WithdrawalPaidValidator.hpp"
#include "WithdrawalRequestedValidator.hpp"
#include "WithdrawalReturnedValidator.hpp"
#include "WithdrawalWithheldValidator.hpp"
#include "generated/cpp/enums/PaymentProvider.hpp"
#include "generated/cpp/enums/PaymentProviderConversions.hpp"
#include "generated/cpp/types/CatalogCode.hpp"
#include "generated/cpp/types/CountryCode.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/RefId.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/reconcile/IsClean.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/RequestJson.hpp"
#include "support/TestAccess.hpp"
#include "support/TestMoney.hpp"
#include "support/TestValues.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::templates;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

// The transaction uuids of the tests' payments.
const std::string kDep1 = test::uuid(1);
const std::string kDep2 = test::uuid(2);
const std::string kDep3 = test::uuid(3);
const std::string kDepX = test::uuid(4);
const std::string kOld  = test::uuid(5);
const std::string kDepH = test::uuid(6);
const std::string kDepR = test::uuid(7);
const std::string kWd1  = test::uuid(11);
const std::string kWd2  = test::uuid(12);
const std::string kWdA  = test::uuid(13);
const std::string kWdB  = test::uuid(14);
const std::string kD1   = test::uuid(21);
const std::string kW1   = test::uuid(22);

// The provider of every payment here, PayplaceCard (19): its name is its clearing account's ref.
const PaymentProvider kProvider = PaymentProvider::PayplaceCard;

// The player of every payment here.
const PlayerId kPlayer = test::strong<PlayerId>(1);

// A payment's transaction, as the account builders and links take it.
boxpp::Uuid transaction(const std::string& uuid) noexcept
{
  return test::strong<boxpp::Uuid>(uuid);
}

Account clearingAccount() noexcept
{
  return providerClearingAccount(kProvider, kEur);
}

Account debtAccount() noexcept
{
  return playerDebtAccount(kPlayer, kEur);
}

Account pendingAccount() noexcept
{
  return playerPendingWithdrawalAccount(kPlayer, kEur);
}

// EUR real money as a request's Funds.
std::string eurJson(const Amount amount) noexcept
{
  return test::fundsJson(kEur, amount);
}

// A payment's fields (Payment) for player 1 and PayplaceCard: its funds and transaction, then
// `more` (",\"field\":…").
std::string paymentJson(const Amount amount, const std::string& uuid, const std::string& more = {}) noexcept
{
  return R"({"player_id":1,"funds":)" + eurJson(amount) + R"(,"provider":19,"transaction_id":")" + uuid + R"(")" + more + "}";
}

// A held deposit's fields (PaymentHold) in EUR, then `more`.
std::string holdJson(const std::string& uuid, const std::string& more = {}) noexcept
{
  return R"({"player_id":1,"money_config":)" + test::moneyJson(kEur) + R"(,"provider":19,"transaction_id":")" + uuid + R"(")" + more + "}";
}

// What the platform adds to a deposit entry: its state row 777, the state in the key (empty: the
// operation's own) and the fee the house absorbs.
DepositExtras depositExtras(const std::string& state = {}, const std::optional<Amount>& houseAbsorbedFee = std::nullopt) noexcept
{
  return test::make<DepositExtrasValidator>({
    .state_row_id       = test::strong<ledger_api::RefId>("777"),
    .state              = state.empty() ? std::nullopt : std::optional<ledger_api::CatalogCode>(test::strong<ledger_api::CatalogCode>(state)),
    .house_absorbed_fee = houseAbsorbedFee ? std::optional<Funds>(test::funds(kEur, *houseAbsorbedFee)) : std::nullopt,
  });
}

DepositApproved approvedOf(const Amount amount, const std::string& uuid = kDep1) noexcept
{
  return test::request<DepositApprovedValidator>(paymentJson(amount, uuid));
}

DepositHeld heldOf(const Amount amount, const std::string& uuid) noexcept
{
  return test::request<DepositHeldValidator>(paymentJson(amount, uuid));
}

WithdrawalRequested requestedOf(const Amount amount, const std::string& uuid = kWd1) noexcept
{
  return test::request<WithdrawalRequestedValidator>(paymentJson(amount, uuid));
}

WithdrawalPaid paidOf(const Amount amount, const std::string& uuid, const std::string& more = {}) noexcept
{
  return test::request<WithdrawalPaidValidator>(paymentJson(amount, uuid, more));
}

DepositChargedBack chargebackOf(const Amount amount, const std::string& uuid, const std::string& status) noexcept
{
  return test::request<DepositChargedBackValidator>(paymentJson(amount, uuid, R"(,"provider_status":")" + status + R"(")"));
}

// The house forgives player 1's EUR debt: the request's fields, then who did it and why (`staff`).
std::string writeOffJson(const std::string& idempotencyKey, const std::string& staff) noexcept
{
  return R"({"player_id":1,"idempotency_key":")" + idempotencyKey + R"(","money_config":)" + test::moneyJson(kEur) + staff + "}";
}

// Who did a staff operation, and why.
const std::string kStaff = R"(,"actor":"admin:7","comment":"support ticket 42")";

DebtWrittenOff writeOffOf(const std::string& idempotencyKey) noexcept
{
  return test::request<DebtWrittenOffValidator>(writeOffJson(idempotencyKey, kStaff));
}

} // namespace

TEST(Payments, DepositCreditsAvailableAndLinksTheTransaction)
{
  MemoryLedger m;
  const auto out = m.ledger.post(deposit::approved(approvedOf(100), depositExtras()));
  ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.balance(clearingAccount()), -100);
  const auto entries = m.journalEntriesByLink(paymentTransactionLink(transaction(kDep1)));
  ASSERT_EQ(entries.size(), 1u);
  const auto* const first = test::modelAt(entries, 0);
  ASSERT_TRUE(first);
  EXPECT_EQ(test::plain(first->idempotency_key()), kDep1 + ":deposit_approved");
  EXPECT_EQ(m.journalEntriesByLink(paymentTransactionStateLink(test::strong<ledger_api::RefId>("777"))).size(), 1u);

  // A repeated webhook can never post twice.
  EXPECT_EQ(m.ledger.post(deposit::approved(approvedOf(100), depositExtras())).result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(m.available(1), 100);
}

TEST(Payments, DepositAbsorbedFeeGoesToPspExpense)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::approved(approvedOf(100), depositExtras("deposit_approved", 3))).result(), PostingResult::Posted);
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.balance(housePspFeeExpenseAccount(kEur, kProvider)), -3);
  EXPECT_EQ(m.balance(clearingAccount()), -97) << "the provider owes us 97";
}

TEST(Payments, ChargebackTurnsIntoDebtAndDepositsRepayItFirst)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::approved(approvedOf(100), depositExtras())).result(), PostingResult::Posted);
  // Player spends 70 elsewhere (P2P to player 2), keeps 30.
  ASSERT_EQ(m.ledger
              .post(templates::p2p::transferred(
                test::request<P2pTransferredValidator>(R"({"from_player_id":1,"to_player_id":2,"funds":)" + eurJson(70) + R"(,"idempotency_key":"p2p"})")))
              .result(),
            PostingResult::Posted);

  const auto out = m.ledger.post(deposit::chargedBack(chargebackOf(100, kDep1, "chargeback")));
  ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
  EXPECT_EQ(m.available(1), 0) << "what the player had is taken back";
  EXPECT_EQ(m.balance(debtAccount()), -70) << "the rest is debt";
  EXPECT_EQ(m.balance(clearingAccount()), 0);

  // Next deposit of 50 repays 50 of the debt, nothing reaches available.
  ASSERT_EQ(m.ledger.post(deposit::approved(approvedOf(50, kDep2), depositExtras())).result(), PostingResult::Posted);
  EXPECT_EQ(m.available(1), 0);
  EXPECT_EQ(m.balance(debtAccount()), -20);

  // Deposit of 30: 20 repays the rest, 10 is available.
  const auto last = m.ledger.post(deposit::approved(approvedOf(30, kDep3), depositExtras()));
  ASSERT_EQ(last.result(), PostingResult::Posted);
  EXPECT_EQ(m.available(1), 10);
  EXPECT_EQ(m.balance(debtAccount()), 0);
  ASSERT_EQ(last.transfers().size(), 2u);
  const auto* const repaid = test::modelAt(last.transfers(), 0);
  ASSERT_TRUE(repaid);
  EXPECT_EQ(repaid->to(), debtAccount()) << "repayment comes straight from the provider";
  EXPECT_EQ(repaid->from(), clearingAccount());
  const auto report = m.reconcile();
  EXPECT_TRUE(ledger::isClean(report)) << test::describe(report);
}

TEST(Payments, DebtWriteOff)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::chargedBack(chargebackOf(40, kDepX, "cb"))).result(), PostingResult::Posted);
  EXPECT_EQ(m.balance(debtAccount()), -40);
  EXPECT_TRUE(test::refused<DebtWrittenOffValidator>(writeOffJson("wo-1", R"(,"comment":"support ticket 42")"))) << "needs actor";
  ASSERT_EQ(m.ledger.post(debt::writtenOff(writeOffOf("wo-1"))).result(), PostingResult::Posted);
  EXPECT_EQ(m.balance(debtAccount()), 0);
  EXPECT_EQ(m.balance(houseBadDebtExpenseAccount(kEur)), -40);
  EXPECT_EQ(m.ledger.post(debt::writtenOff(writeOffOf("wo-2"))).result(), PostingResult::PreconditionFailed);
}

TEST(Payments, HeldDepositReleasedRepaysDebtAndClosesTheHold)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::chargedBack(chargebackOf(15, kOld, "cb"))).result(), PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(deposit::held(heldOf(100, kDepH), depositExtras("held"))).result(), PostingResult::Posted);
  EXPECT_EQ(m.balance(playerDepositHoldAccount(kPlayer, kEur, transaction(kDepH))), 100);
  EXPECT_EQ(m.available(1), 0);

  ASSERT_EQ(m.ledger.post(deposit::released(test::request<DepositReleasedValidator>(holdJson(kDepH)), depositExtras("prm_approved"))).result(),
            PostingResult::Posted);
  EXPECT_EQ(m.available(1), 85);
  EXPECT_EQ(m.balance(debtAccount()), 0);
  EXPECT_EQ(test::statusOf(m.account(playerDepositHoldAccount(kPlayer, kEur, transaction(kDepH)))), AccountStatus::Closed);
}

TEST(Payments, HeldDepositRefundedToPayer)
{
  MemoryLedger m;
  // reason: DepositRefundedByPrmPersonMismatch (80)
  const auto refund = test::request<DepositRefundedValidator>(holdJson(kDepR, R"(,"reason_id":80)"));
  ASSERT_EQ(m.ledger.post(deposit::held(heldOf(100, kDepR), depositExtras("held"))).result(), PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(deposit::refunded(refund, depositExtras("prm_refunded"))).result(), PostingResult::Posted);
  EXPECT_EQ(m.balance(clearingAccount()), 0);
  EXPECT_EQ(m.available(1), 0);
  EXPECT_EQ(m.ledger.post(deposit::refunded(refund, depositExtras("prm_refunded_again"))).result(), PostingResult::PreconditionFailed);
}

TEST(Payments, WithdrawalLifecycle)
{
  MemoryLedger m;
  m.fund(1, 500);
  ASSERT_EQ(m.ledger.post(withdrawal::requested(requestedOf(200))).result(), PostingResult::Posted);
  EXPECT_EQ(m.available(1), 300);
  EXPECT_EQ(m.balance(pendingAccount()), 200);

  // The provider's success webhook: fee to the house, tax to the authority, rest to the provider.
  const auto tax = test::make<WithdrawalExtrasValidator>({
    .tax         = test::funds(kEur, 15),
    .tax_country = test::strong<ledger_api::CountryCode>("BR"),
  });
  ASSERT_EQ(m.ledger.post(withdrawal::paid(paidOf(200, kWd1, R"(,"fee_to_house":)" + eurJson(5)), tax)).result(), PostingResult::Posted);
  EXPECT_EQ(m.balance(pendingAccount()), 0);
  EXPECT_EQ(m.balance(clearingAccount()), 180);
  EXPECT_EQ(m.balance(houseFeeIncomeAccount(kEur)), 5);
  EXPECT_EQ(m.balance(taxPayableAccount(test::strong<ledger_api::CountryCode>("BR"), kEur)), 15);

  // Can't pay out more than is pending.
  EXPECT_EQ(m.ledger.post(withdrawal::paid(paidOf(10, kWd2))).result(), PostingResult::InsufficientFunds);
}

TEST(Payments, WithdrawalCancelAndPrmDecline)
{
  MemoryLedger m;
  m.fund(1, 500);
  ASSERT_EQ(m.ledger.post(withdrawal::requested(requestedOf(100, kWdA))).result(), PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawal::requested(requestedOf(150, kWdB))).result(), PostingResult::Posted);
  // reasons: WithdrawalCancelByPlayer (9), WithdrawalDeclineByPrm (8)
  ASSERT_EQ(m.ledger.post(withdrawal::returned(test::request<WithdrawalReturnedValidator>(paymentJson(100, kWdA, R"(,"reason_id":9)")))).result(),
            PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawal::withheld(test::request<WithdrawalWithheldValidator>(paymentJson(150, kWdB, R"(,"reason_id":8)")))).result(),
            PostingResult::Posted);
  EXPECT_EQ(m.available(1), 350);
  EXPECT_EQ(m.balance(playerWithheldAccount(kPlayer, kEur, transaction(kWdB))), 150) << "still the player's, not playable";

  // Confiscation is a separate reason, from the withheld bucket (from: Withheld, 3).
  const auto confiscationJson = [](const std::string& staff) noexcept
  {
    return R"({"player_id":1,"idempotency_key":"c","funds":)" + eurJson(150) + R"(,"from":3,"transaction_id":")" + kWdB + R"(")" + staff + "}";
  };
  EXPECT_TRUE(test::refused<FundsConfiscatedValidator>(confiscationJson(R"(,"comment":"support ticket 42")"))) << "needs actor";
  ASSERT_EQ(m.ledger.post(funds::confiscated(test::request<FundsConfiscatedValidator>(confiscationJson(kStaff)))).result(), PostingResult::Posted);
  EXPECT_EQ(m.balance(houseConfiscationAccount(kEur)), 150);
  EXPECT_TRUE(ledger::isClean(m.reconcile()));
}

TEST(Payments, NetDepositIsDepositsMinusWithdrawals)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(deposit::approved(approvedOf(100, kD1), depositExtras())).result(), PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawal::requested(requestedOf(50, kW1))).result(), PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(withdrawal::paid(paidOf(50, kW1))).result(), PostingResult::Posted);
  // provider_clearing per player isn't a thing; net deposit comes from the player's transfers with
  // the provider: here simply −clearing balance for a single-player ledger.
  EXPECT_EQ(-m.balance(clearingAccount()), 50);
}
