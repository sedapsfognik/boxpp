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
#include "generated/cpp/types/ExternalRefId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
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

// What the platform adds to a deposit entry: its state row 777, the state in the key (empty: the
// operation's own) and the fee the house absorbs.
DepositExtras depositExtras(const std::string& state = {}, const std::optional<std::int64_t>& houseAbsorbedFee = std::nullopt) noexcept
{
  return test::make<DepositExtrasValidator>({
    .state_row_id       = test::strong<ledger_api::ExternalRefId>("777"),
    .state              = state.empty() ? std::nullopt : std::optional<ledger_api::CatalogCode>(test::strong<ledger_api::CatalogCode>(state)),
    .house_absorbed_fee = houseAbsorbedFee ? std::optional<Funds>(test::funds(kEur, *houseAbsorbedFee)) : std::nullopt,
  });
}

DepositApproved approvedOf(const std::int64_t amount, const std::string& uuid = kDeposit1) noexcept
{
  return test::request<DepositApprovedValidator>(paymentJson(amount, uuid));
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
  MemoryLedger memoryLedger;
  const PostingOutcome approved = memoryLedger.ledger.post(deposit::approved(approvedOf(100), depositExtras()));
  ASSERT_EQ(approved.result(), PostingResult::Posted) << test::refusalWords(approved);
  EXPECT_EQ(memoryLedger.available(1), 100);
  EXPECT_EQ(memoryLedger.balance(clearingAccount()), -100);
  const std::vector<JournalEntryData> entries = memoryLedger.journalEntriesByLink(paymentTransactionLink(transaction(kDeposit1)));
  ASSERT_EQ(entries.size(), 1u);
  const JournalEntryData* const first = test::modelAt(entries, 0);
  ASSERT_TRUE(first);
  EXPECT_EQ(test::plainValue(first->idempotency_key()), kDeposit1 + ":deposit_approved");
  EXPECT_EQ(memoryLedger.journalEntriesByLink(paymentTransactionStateLink(test::strong<ledger_api::ExternalRefId>("777"))).size(), 1u);

  // A repeated webhook can never post twice.
  EXPECT_EQ(memoryLedger.ledger.post(deposit::approved(approvedOf(100), depositExtras())).result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(memoryLedger.available(1), 100);
}

TEST(Payments, DepositAbsorbedFeeGoesToPspExpense)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(deposit::approved(approvedOf(100), depositExtras("deposit_approved", 3))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 100);
  EXPECT_EQ(memoryLedger.balance(housePspFeeExpenseAccount(kEur, kProvider)), -3);
  EXPECT_EQ(memoryLedger.balance(clearingAccount()), -97) << "the provider owes us 97";
}

TEST(Payments, ChargebackTurnsIntoDebtAndDepositsRepayItFirst)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(deposit::approved(approvedOf(100), depositExtras())).result(), PostingResult::Posted);
  // Player spends 70 elsewhere (P2P to player 2), keeps 30.
  ASSERT_EQ(memoryLedger.ledger
              .post(templates::p2p::transferred(
                test::request<P2pTransferredValidator>(R"({"from_player_id":1,"to_player_id":2,"funds":)" + eurJson(70) + R"(,"idempotency_key":"p2p"})")))
              .result(),
            PostingResult::Posted);

  const PostingOutcome chargedBack = memoryLedger.ledger.post(deposit::chargedBack(chargebackOf(100, kDeposit1, "chargeback")));
  ASSERT_EQ(chargedBack.result(), PostingResult::Posted) << test::refusalWords(chargedBack);
  EXPECT_EQ(memoryLedger.available(1), 0) << "what the player had is taken back";
  EXPECT_EQ(memoryLedger.balance(debtAccount()), -70) << "the rest is debt";
  EXPECT_EQ(memoryLedger.balance(clearingAccount()), 0);

  // Next deposit of 50 repays 50 of the debt, nothing reaches available.
  ASSERT_EQ(memoryLedger.ledger.post(deposit::approved(approvedOf(50, kDeposit2), depositExtras())).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 0);
  EXPECT_EQ(memoryLedger.balance(debtAccount()), -20);

  // Deposit of 30: 20 repays the rest, 10 is available.
  const PostingOutcome last = memoryLedger.ledger.post(deposit::approved(approvedOf(30, kDeposit3), depositExtras()));
  ASSERT_EQ(last.result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 10);
  EXPECT_EQ(memoryLedger.balance(debtAccount()), 0);
  ASSERT_EQ(last.transfers().size(), 2u);
  const PostedTransfer* const repaid = test::modelAt(last.transfers(), 0);
  ASSERT_TRUE(repaid);
  EXPECT_EQ(repaid->to(), debtAccount()) << "repayment comes straight from the provider";
  EXPECT_EQ(repaid->from(), clearingAccount());
  const ReconcileReport report = memoryLedger.reconcile();
  EXPECT_TRUE(ledger::isClean(report)) << test::findingsText(report);
}

TEST(Payments, DebtWriteOff)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(deposit::chargedBack(chargebackOf(40, kChargedBackDeposit, "cb"))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.balance(debtAccount()), -40);
  EXPECT_TRUE(test::refused<DebtWrittenOffValidator>(writeOffJson("wo-1", R"(,"comment":"support ticket 42")"))) << "needs actor";
  ASSERT_EQ(memoryLedger.ledger.post(debt::writtenOff(writeOffOf("wo-1"))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.balance(debtAccount()), 0);
  EXPECT_EQ(memoryLedger.balance(houseBadDebtExpenseAccount(kEur)), -40);
  EXPECT_EQ(memoryLedger.ledger.post(debt::writtenOff(writeOffOf("wo-2"))).result(), PostingResult::PreconditionFailed);
}

TEST(Payments, HeldDepositReleasedRepaysDebtAndClosesTheHold)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(deposit::chargedBack(chargebackOf(15, kOldDeposit, "cb"))).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(deposit::held(heldOf(100, kHeldDeposit), depositExtras("held"))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.balance(playerDepositHoldAccount(kPlayer, kEur, transaction(kHeldDeposit))), 100);
  EXPECT_EQ(memoryLedger.available(1), 0);

  ASSERT_EQ(
    memoryLedger.ledger.post(deposit::released(test::request<DepositReleasedValidator>(holdJson(kHeldDeposit)), depositExtras("prm_approved"))).result(),
    PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 85);
  EXPECT_EQ(memoryLedger.balance(debtAccount()), 0);
  EXPECT_EQ(test::statusOf(memoryLedger.account(playerDepositHoldAccount(kPlayer, kEur, transaction(kHeldDeposit)))), AccountStatus::Closed);
}

TEST(Payments, HeldDepositRefundedToPayer)
{
  MemoryLedger memoryLedger;
  // reason: DepositRefundedByPrmPersonMismatch (80)
  const DepositRefunded refund = test::request<DepositRefundedValidator>(holdJson(kRefundedDeposit, R"(,"reason_id":80)"));
  ASSERT_EQ(memoryLedger.ledger.post(deposit::held(heldOf(100, kRefundedDeposit), depositExtras("held"))).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(deposit::refunded(refund, depositExtras("prm_refunded"))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.balance(clearingAccount()), 0);
  EXPECT_EQ(memoryLedger.available(1), 0);
  EXPECT_EQ(memoryLedger.ledger.post(deposit::refunded(refund, depositExtras("prm_refunded_again"))).result(), PostingResult::PreconditionFailed);
}

TEST(Payments, WithdrawalLifecycle)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 500);
  ASSERT_EQ(memoryLedger.ledger.post(withdrawal::requested(requestedOf(200))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 300);
  EXPECT_EQ(memoryLedger.balance(pendingAccount()), 200);

  // The provider's success webhook: fee to the house, tax to the authority, rest to the provider.
  const WithdrawalExtras tax = test::make<WithdrawalExtrasValidator>({
    .tax         = test::funds(kEur, 15),
    .tax_country = test::strong<ledger_api::CountryCode>("BR"),
  });
  ASSERT_EQ(memoryLedger.ledger.post(withdrawal::paid(paidOf(200, kWithdrawal1, R"(,"fee_to_house":)" + eurJson(5)), tax)).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.balance(pendingAccount()), 0);
  EXPECT_EQ(memoryLedger.balance(clearingAccount()), 180);
  EXPECT_EQ(memoryLedger.balance(houseFeeIncomeAccount(kEur)), 5);
  EXPECT_EQ(memoryLedger.balance(taxPayableAccount(test::strong<ledger_api::CountryCode>("BR"), kEur)), 15);

  // Can't pay out more than is pending.
  EXPECT_EQ(memoryLedger.ledger.post(withdrawal::paid(paidOf(10, kWithdrawal2))).result(), PostingResult::InsufficientFunds);
}

TEST(Payments, WithdrawalCancelAndPrmDecline)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 500);
  ASSERT_EQ(memoryLedger.ledger.post(withdrawal::requested(requestedOf(100, kCancelledWithdrawal))).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(withdrawal::requested(requestedOf(150, kWithheldWithdrawal))).result(), PostingResult::Posted);
  // reasons: WithdrawalCancelByPlayer (9), WithdrawalDeclineByPrm (8)
  ASSERT_EQ(
    memoryLedger.ledger.post(withdrawal::returned(test::request<WithdrawalReturnedValidator>(paymentJson(100, kCancelledWithdrawal, R"(,"reason_id":9)"))))
      .result(),
    PostingResult::Posted);
  ASSERT_EQ(
    memoryLedger.ledger.post(withdrawal::withheld(test::request<WithdrawalWithheldValidator>(paymentJson(150, kWithheldWithdrawal, R"(,"reason_id":8)"))))
      .result(),
    PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(1), 350);
  EXPECT_EQ(memoryLedger.balance(playerWithheldAccount(kPlayer, kEur, transaction(kWithheldWithdrawal))), 150) << "still the player's, not playable";

  // Confiscation is a separate reason, from the withheld bucket (from: Withheld, 3).
  const auto confiscationJson = [](const std::string& staff) noexcept
  {
    return R"({"player_id":1,"idempotency_key":"c","funds":)" + eurJson(150) + R"(,"from":3,"transaction_id":")" + kWithheldWithdrawal + R"(")" + staff + "}";
  };
  EXPECT_TRUE(test::refused<FundsConfiscatedValidator>(confiscationJson(R"(,"comment":"support ticket 42")"))) << "needs actor";
  ASSERT_EQ(memoryLedger.ledger.post(funds::confiscated(test::request<FundsConfiscatedValidator>(confiscationJson(kStaff)))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.balance(houseConfiscationAccount(kEur)), 150);
  EXPECT_TRUE(ledger::isClean(memoryLedger.reconcile()));
}

TEST(Payments, NetDepositIsDepositsMinusWithdrawals)
{
  MemoryLedger memoryLedger;
  ASSERT_EQ(memoryLedger.ledger.post(deposit::approved(approvedOf(100, kNetDeposit), depositExtras())).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(withdrawal::requested(requestedOf(50, kNetWithdrawal))).result(), PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger.post(withdrawal::paid(paidOf(50, kNetWithdrawal))).result(), PostingResult::Posted);
  // provider_clearing per player isn't a thing; net deposit comes from the player's transfers with
  // the provider: here simply −clearing balance for a single-player ledger.
  EXPECT_EQ(-memoryLedger.balance(clearingAccount()), 50);
}
