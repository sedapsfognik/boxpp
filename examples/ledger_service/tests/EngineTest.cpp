#include "AccountFlowValidator.hpp"
#include "AccountRefTypeDefValidator.hpp"
#include "AccountTypeDefValidator.hpp"
#include "JournalEntryDataValidator.hpp"
#include "LedgerOperationDefValidator.hpp"
#include "LinkTypeDefValidator.hpp"
#include "OwnerTypeDefValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PromoCreditedValidator.hpp"
#include "generated/cpp/types/CatalogCode.hpp"
#include "generated/cpp/types/CatalogNotes.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/BalanceView.hpp"
#include "logic/core/Catalog.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/Plans.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"
#include "service/reconcile/IsClean.hpp"
#include "service/reconcile/Reconciler.hpp"
#include "storage/engine/Ledger.hpp"
#include "support/CheckedReads.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/MemoryStorage.hpp"
#include "support/P2pSpec.hpp"
#include "support/RequestJson.hpp"
#include "support/TestAccess.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestMoney.hpp"
#include "support/TestOptions.hpp"
#include "support/TestReconcileOptions.hpp"
#include "support/TestValues.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using ledger::test::availableAccount;
using ledger::test::kEur;
using ledger::test::kUsd;
using ledger::test::MemoryLedger;
using ledger::test::must;
using ledger::test::p2pSpec;
using ledger::test::strong;

namespace
{

// `spec` with its draft's fields changed by `change` (its planner kept).
JournalEntrySpec changed(const JournalEntrySpec& spec, const std::function<void(JournalEntryDraft::Fields&)>& change) noexcept
{
  JournalEntryDraft::Fields fields = spec.fields();
  change(fields);
  return must(operations::getJournalEntrySpec(fields, spec.planner));
}

// A journal entry of `ledgerOperation` (version 1) for `reason`: these transfers and links, or none and the
// planner, which may read `reads`.
JournalEntrySpec draft(const LedgerOperation ledgerOperation,
                       const UpdateBalanceReason reason,
                       std::vector<TransferLine> transfers,
                       std::vector<JournalEntryLink> links = {},
                       std::vector<Account> reads          = {},
                       Planner planner                     = nullptr) noexcept
{
  return must(operations::getJournalEntrySpec(
    {
      .operation_id      = ledgerOperation,
      .operation_version = version1(),
      .reason_id         = reason,
      .links             = std::move(links),
      .transfers         = std::move(transfers),
      .reads             = std::move(reads),
    },
    std::move(planner)));
}

// A P2pTransferred whose transfers the planner decides, reading `reads`.
JournalEntrySpec plannedEntry(std::vector<Account> reads, Planner planner) noexcept
{
  return draft(LedgerOperation::P2pTransferred, UpdateBalanceReason::TransferMoneyP2P, {}, {}, std::move(reads), std::move(planner));
}

// The chart's definitions, from their parts.
OwnerTypeDef ownerTypeDef(const OwnerType id, const std::string& code, const bool hasOwnerId) noexcept
{
  return test::make<OwnerTypeDefValidator>({
    .id           = id,
    .code         = strong<ledger_api::CatalogCode>(code),
    .has_owner_id = hasOwnerId,
  });
}

AccountTypeDef accountTypeDef(const AccountType id,
                              const std::string& code,
                              const OwnerType owner,
                              const std::optional<AccountRefType>& ref,
                              const bool allowNegative,
                              const std::string& notes) noexcept
{
  return test::make<AccountTypeDefValidator>({
    .id             = id,
    .code           = strong<ledger_api::CatalogCode>(code),
    .owner_type_id  = owner,
    .ref_type_id    = ref,
    .allow_negative = allowNegative,
    .notes          = strong<ledger_api::CatalogNotes>(notes),
  });
}

LedgerOperationDef getOperationDef(const LedgerOperation id, const std::string& code, const std::vector<std::pair<AccountType, AccountType>>& flows) noexcept
{
  std::vector<AccountFlow> allowed;
  for (const auto& [from, to] : flows)
  {
    allowed.push_back(test::make<AccountFlowValidator>({
      .from_type_id = from,
      .to_type_id   = to,
    }));
  }

  return test::make<LedgerOperationDefValidator>({
    .operation_id      = id,
    .operation_version = version1(),
    .code              = strong<ledger_api::CatalogCode>(code),
    .flows             = allowed,
    .requires_actor    = false,
    .enabled           = true,
  });
}

} // namespace

TEST(Engine, PostsTransfersAndDerivesPostings)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  const JournalEntryLink round = operations::getGameRoundLink(strong<ledger_api::ExternalRefId>("r1"));

  const JournalEntrySpec spec = changed(p2pSpec(1, 2, 30, "t1"),
                                        [&round](JournalEntryDraft::Fields& fields) noexcept
                                        {
                                          fields.links = {round};
                                        });

  const PostingOutcome posted = memoryLedger.ledger.post(spec);
  ASSERT_EQ(posted.result(), PostingResult::Posted) << test::refusalWords(posted);
  EXPECT_EQ(memoryLedger.available(1), 70);
  EXPECT_EQ(memoryLedger.available(2), 30);
  EXPECT_EQ(test::balanceAfter(posted, availableAccount(1)), 70);
  ASSERT_EQ(posted.transfers().size(), 1u);
  const std::optional<JournalEntryData> journalEntry = memoryLedger.getJournalEntry(posted);
  ASSERT_TRUE(journalEntry);
  EXPECT_EQ(JournalEntryDataValidator::toLedgerOperationRef(*journalEntry), version1Of(LedgerOperation::P2pTransferred));
  EXPECT_EQ(test::plainValue(journalEntry->idempotency_key()), "t1");
  ASSERT_EQ(journalEntry->links().size(), 1u);
  ASSERT_EQ(journalEntry->transfers().size(), 1u);
  ASSERT_EQ(journalEntry->postings().size(), 2u);
  const PostingData* const debit  = test::modelAt(journalEntry->postings(), 0);
  const PostingData* const credit = test::modelAt(journalEntry->postings(), 1);
  ASSERT_TRUE(debit && credit);
  EXPECT_EQ(debit->amount().value(), -30);
  EXPECT_EQ(debit->balance_after().value(), 70);
  EXPECT_EQ(debit->seq().value(), 2u); // seq 1 was the funding
  EXPECT_EQ(credit->amount().value(), 30);
  EXPECT_EQ(credit->seq().value(), 1u);
  EXPECT_EQ(memoryLedger.getJournalEntriesByLink(round).size(), 1u);
  EXPECT_TRUE(isClean(memoryLedger.reconcile()));
}

TEST(Engine, InsufficientFundsWritesNothing)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 10);
  const PostingOutcome refused = memoryLedger.ledger.post(p2pSpec(1, 2, 11, "t"));
  EXPECT_EQ(refused.result(), PostingResult::InsufficientFunds);
  EXPECT_EQ(memoryLedger.available(1), 10);
  EXPECT_FALSE(memoryLedger.getAccount(availableAccount(2))) << "lazily created account rolled back";
  EXPECT_FALSE(memoryLedger.getJournalEntry(strong<JournalEntryId>(2))) << "only the funding entry exists";
  // The key is free again: a later valid request with it succeeds.
  memoryLedger.fund(1, 5);
  EXPECT_EQ(memoryLedger.ledger.post(p2pSpec(1, 2, 11, "t")).result(), PostingResult::Posted);
}

TEST(Engine, IdempotencyReturnsTheOriginalEntry)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  const PostingOutcome first = memoryLedger.ledger.post(p2pSpec(1, 2, 30, "same"));
  const PostingOutcome again = memoryLedger.ledger.post(p2pSpec(1, 2, 30, "same"));
  EXPECT_EQ(again.result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(again.journal_entry_id(), first.journal_entry_id());
  EXPECT_EQ(memoryLedger.available(1), 70) << "posted once";

  const PostingOutcome conflict = memoryLedger.ledger.post(p2pSpec(1, 2, 31, "same"));
  EXPECT_EQ(conflict.result(), PostingResult::IdempotencyConflict);
  EXPECT_EQ(conflict.journal_entry_id(), first.journal_entry_id());
  EXPECT_EQ(memoryLedger.available(1), 70);
}

TEST(Engine, NegativeAllowedOnlyWhereTheTypeSaysSo)
{
  MemoryLedger memoryLedger;

  // house_bonus_expense may go negative (it is the source of promo money).
  const PostingOutcome credited = memoryLedger.ledger.post(LedgerService::planPromoCredited(test::request<PromoCreditedValidator>(
    R"({"player_id":1,"idempotency_key":"p1","reason_id":19,"campaign_id":"welcome","funds":)" + test::fundsJson(kEur, 50) + "}")));

  ASSERT_EQ(credited.result(), PostingResult::Posted) << test::refusalWords(credited);
  EXPECT_EQ(memoryLedger.getBalance(operations::getHouseBonusExpenseAccount(kEur, strong<ledger_api::ExternalRefId>("welcome"))), -50);
}

TEST(Engine, ClosedAccountsRejectPostings)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 10);
  memoryLedger.fund(2, 1);
  ASSERT_EQ(memoryLedger.ledger.post(p2pSpec(2, 1, 1)).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.ledger.closeAccount(availableAccount(2)), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.ledger.closeAccount(availableAccount(2)), PostingResult::AlreadyPosted) << "idempotent";
  EXPECT_EQ(memoryLedger.ledger.closeAccount(availableAccount(1)), PostingResult::PreconditionFailed) << "balance not 0";
  EXPECT_EQ(memoryLedger.ledger.post(p2pSpec(1, 2, 5)).result(), PostingResult::AccountClosed);
  EXPECT_EQ(memoryLedger.available(1), 11);
}

TEST(Engine, CloseAfterRequiresZeroBalance)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 10);

  const JournalEntrySpec closing = changed(p2pSpec(1, 2, 4),
                                           [](JournalEntryDraft::Fields& fields) noexcept
                                           {
                                             fields.close_after = {availableAccount(1)};
                                           });

  EXPECT_EQ(memoryLedger.ledger.post(closing).result(), PostingResult::PreconditionFailed);

  const JournalEntrySpec emptying = changed(closing,
                                            [](JournalEntryDraft::Fields& fields) noexcept
                                            {
                                              fields.transfers = {operations::transfer(availableAccount(1), availableAccount(2), strong<PositiveCents>(10))};
                                            });

  ASSERT_EQ(memoryLedger.ledger.post(emptying).result(), PostingResult::Posted);
  EXPECT_EQ(test::getStatusOf(memoryLedger.getAccount(availableAccount(1))), AccountStatus::Closed);
}

TEST(Engine, PlannerDecidesOnLockedBalances)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 40);

  // Move half of whatever player 1 has; a transfer of 0 is none.
  const PostingOutcome halved = memoryLedger.ledger.post(plannedEntry(
    {availableAccount(1), availableAccount(2)},
    [](const BalanceView& balances) noexcept
    {
      return operations::moves({operations::transferIfAny(availableAccount(1), availableAccount(2), asCents(balances.getBalance(availableAccount(1)) / 2)),
                                operations::transferIfAny(availableAccount(2), availableAccount(1), asCents(0))});
    }));

  ASSERT_EQ(halved.result(), PostingResult::Posted) << test::refusalWords(halved);
  EXPECT_EQ(memoryLedger.available(1), 20);
  EXPECT_EQ(halved.transfers().size(), 1u);
}

TEST(Engine, PlannerRejectionsAndMisuse)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 40);

  const PostingOutcome rejectedByPlanner = memoryLedger.ledger.post(plannedEntry({availableAccount(1)},
                                                                                 [](const BalanceView&) noexcept
                                                                                 {
                                                                                   return rejected("not today");
                                                                                 }));

  EXPECT_EQ(rejectedByPlanner.result(), PostingResult::PreconditionFailed);
  EXPECT_EQ(test::refusalWords(rejectedByPlanner), "not today");

  const JournalEntrySpec undeclaredRead = plannedEntry({availableAccount(1)},
                                                       [](const BalanceView& balances) noexcept
                                                       {
                                                         balances.getBalance(availableAccount(3)); // not declared → not locked
                                                         return ledger::planned({});
                                                       });

  EXPECT_EQ(memoryLedger.ledger.post(undeclaredRead).result(), PostingResult::Invalid);

  const JournalEntrySpec undeclaredTarget =
    plannedEntry({availableAccount(1)},
                 [](const BalanceView&) noexcept
                 {
                   return ledger::planned({operations::transfer(availableAccount(1), availableAccount(9), strong<PositiveCents>(1))});
                 });

  EXPECT_EQ(memoryLedger.ledger.post(undeclaredTarget).result(), PostingResult::Invalid);

  const PostingOutcome none = memoryLedger.ledger.post(plannedEntry({availableAccount(1)},
                                                                    [](const BalanceView&) noexcept
                                                                    {
                                                                      return ledger::planned({});
                                                                    }));

  EXPECT_EQ(none.result(), PostingResult::NothingToPost) << "a planner that moves nothing is not an error";
  EXPECT_FALSE(none.journal_entry_id());
  EXPECT_EQ(memoryLedger.available(1), 40);
}

TEST(Engine, ReversalMirrorsOnceAndOnlyOnce)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  const PostingOutcome original = memoryLedger.ledger.post(p2pSpec(1, 2, 30, "x"));
  ASSERT_TRUE(original.journal_entry_id()) << test::refusalWords(original);
  const JournalEntryId posted   = *original.journal_entry_id();
  const PostingOutcome reversed = memoryLedger.ledger.reverse(posted, UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test"));
  ASSERT_EQ(reversed.result(), PostingResult::Posted) << test::refusalWords(reversed);
  ASSERT_TRUE(reversed.journal_entry_id());
  const JournalEntryId reversal = *reversed.journal_entry_id();
  EXPECT_EQ(memoryLedger.available(1), 100);
  EXPECT_EQ(memoryLedger.available(2), 0);
  const std::optional<JournalEntryData> journalEntry = memoryLedger.getJournalEntry(reversal);
  ASSERT_TRUE(journalEntry);
  EXPECT_EQ(journalEntry->reverses_journal_entry_id(), posted);
  EXPECT_EQ(journalEntry->reason_id(), UpdateBalanceReason::ManualBalanceEdit);

  const PostingOutcome again = memoryLedger.ledger.reverse(posted, UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test"));
  EXPECT_EQ(again.result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(again.journal_entry_id(), reversal);
  EXPECT_EQ(memoryLedger.ledger.reverse(reversal, UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test")).result(), PostingResult::Invalid)
    << "no reversal of a reversal";
  EXPECT_EQ(memoryLedger.ledger.reverse(strong<JournalEntryId>(12345), UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test")).result(),
            PostingResult::Invalid);
  EXPECT_TRUE(isClean(memoryLedger.reconcile()));
}

TEST(Engine, ReversalFailsWhenTheMoneyIsGone)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  const PostingOutcome original = memoryLedger.ledger.post(p2pSpec(1, 2, 30));
  ASSERT_TRUE(original.journal_entry_id()) << test::refusalWords(original);
  ASSERT_EQ(memoryLedger.ledger.post(p2pSpec(2, 3, 30)).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.ledger.reverse(*original.journal_entry_id(), UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test")).result(),
            PostingResult::InsufficientFunds);
}

TEST(Engine, MultiMoneyConfigEntryBalancesPerMoneyConfig)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100, kEur);
  memoryLedger.fund(1, 100, kUsd);

  const JournalEntrySpec inTwoCurrencies = draft(LedgerOperation::P2pTransferred,
                                                 UpdateBalanceReason::TransferMoneyP2P,
                                                 {operations::transfer(availableAccount(1, kEur), availableAccount(2, kEur), strong<PositiveCents>(10)),
                                                  operations::transfer(availableAccount(1, kUsd), availableAccount(2, kUsd), strong<PositiveCents>(20))});

  ASSERT_EQ(memoryLedger.ledger.post(inTwoCurrencies).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(2, kUsd), 20);
  EXPECT_TRUE(isClean(memoryLedger.reconcile()));
}

TEST(Engine, RetriesDeadlocksThenGivesUp)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  memoryLedger.storage->injectRetryableFailures(2);
  EXPECT_EQ(memoryLedger.ledger.post(p2pSpec(1, 2, 1)).result(), PostingResult::Posted);
  memoryLedger.storage->injectRetryableFailures(10);
  EXPECT_EQ(memoryLedger.ledger.post(p2pSpec(1, 2, 1)).result(), PostingResult::Unavailable); // nothing posted
  EXPECT_EQ(memoryLedger.available(2), 1);
}

TEST(Engine, PostInTransactionLeavesCommitToTheCaller)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  {
    const boxpp::StorageResult<std::unique_ptr<StorageTx>> begun = memoryLedger.storage->begin();
    const std::unique_ptr<StorageTx>* const transaction          = valueOf(begun);
    ASSERT_TRUE(transaction && *transaction);
    ASSERT_EQ(memoryLedger.ledger.postInTransaction(**transaction, p2pSpec(1, 2, 10)).result(), PostingResult::Posted);
    EXPECT_TRUE((*transaction)->rollback().ok());
  }

  EXPECT_EQ(memoryLedger.available(2), 0);
  {
    const boxpp::StorageResult<std::unique_ptr<StorageTx>> begun = memoryLedger.storage->begin();
    const std::unique_ptr<StorageTx>* const transaction          = valueOf(begun);
    ASSERT_TRUE(transaction && *transaction);
    ASSERT_EQ(memoryLedger.ledger.postInTransaction(**transaction, p2pSpec(1, 2, 10)).result(), PostingResult::Posted);
    ASSERT_EQ(memoryLedger.ledger.postInTransaction(**transaction, p2pSpec(2, 3, 4)).result(), PostingResult::Posted);
    EXPECT_TRUE((*transaction)->commit().ok());
  }

  EXPECT_EQ(memoryLedger.available(2), 6);
  EXPECT_EQ(memoryLedger.available(3), 4);
}

TEST(Engine, BalancesOfOwner)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(1, 100);
  memoryLedger.fund(1, 7, kUsd);
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planPokerBoughtIn(test::request<PokerBoughtInValidator>(
                R"({"player_id":1,"idempotency_key":"b","reason_id":12,"table_id":"t1","funds":)" + test::fundsJson(kEur, 40) + "}")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(memoryLedger.getBalances(OwnerType::Player, 1).size(), 3u);
  const std::vector<AccountData> balances = memoryLedger.getBalances(OwnerType::Player, 1, kEur);
  ASSERT_EQ(balances.size(), 2u);
  std::int64_t total = 0;
  for (const AccountData& account : balances)
  {
    total += account.balance().value();
  }

  EXPECT_EQ(total, 100);
}

// The engine is game-agnostic: it knows only the catalog it is given. A catalog that gives the
// spec's values other meanings (here a seat and a dealer bank for a card game) works the same; a new
// game's own values start in the YAML enums.
TEST(Engine, WorksOnAnyCatalog)
{
  const std::shared_ptr<Catalog> catalog = std::make_shared<Catalog>();
  catalog->addOwnerType(ownerTypeDef(OwnerType::Player, "player", true));
  catalog->addOwnerType(ownerTypeDef(OwnerType::House, "house", false));
  catalog->addAccountRefType(test::make<AccountRefTypeDefValidator>({
    .id   = AccountRefType::GameSession,
    .code = strong<ledger_api::CatalogCode>("seat"),
  }));

  catalog->addLinkType(test::make<LinkTypeDefValidator>({
    .id   = LinkType::GameRound,
    .code = strong<ledger_api::CatalogCode>("game_round"),
  }));

  catalog->addAccountType(accountTypeDef(AccountType::PlayerAvailable, "cash", OwnerType::Player, std::nullopt, false, "Cash"));
  catalog->addAccountType(accountTypeDef(AccountType::PlayerInPlay, "seat", OwnerType::Player, AccountRefType::GameSession, false, "Chips at a seat"));
  catalog->addAccountType(accountTypeDef(AccountType::HouseRake, "dealer_bank", OwnerType::House, std::nullopt, true, "House bank"));
  catalog->addAccountType(accountTypeDef(AccountType::HouseOpeningBalance, "opening", OwnerType::House, std::nullopt, true, "Opening"));
  catalog->addOperation(getOperationDef(LedgerOperation::BalanceOpened, "fund", {{AccountType::HouseOpeningBalance, AccountType::PlayerAvailable}}));
  catalog->addOperation(getOperationDef(LedgerOperation::PokerBoughtIn, "sit", {{AccountType::PlayerAvailable, AccountType::PlayerInPlay}}));
  catalog->addOperation(getOperationDef(
    LedgerOperation::PokerHandSettled, "settle", {{AccountType::PlayerInPlay, AccountType::HouseRake}, {AccountType::HouseRake, AccountType::PlayerInPlay}}));
  ASSERT_TRUE(catalog->ok()) << test::firstError(*catalog);

  const auto storage = std::make_shared<MemoryStorage>();
  Ledger ledger(catalog, storage, test::testOptions());
  // This catalog's accounts aren't the standard chart's: no account builder names them.
  const Account seatAccount = test::anyAccount(AccountType::PlayerInPlay, 1, kEur, "shoe-7:seat-2");
  const Account bankAccount = test::anyAccount(AccountType::HouseRake, 0, kEur);
  ASSERT_EQ(ledger
              .post(draft(LedgerOperation::BalanceOpened,
                          UpdateBalanceReason::Initial,
                          {operations::transfer(test::anyAccount(AccountType::HouseOpeningBalance, 0, kEur), availableAccount(1), strong<PositiveCents>(100))}))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(
    ledger
      .post(
        draft(LedgerOperation::PokerBoughtIn, UpdateBalanceReason::BuyIn, {operations::transfer(availableAccount(1), seatAccount, strong<PositiveCents>(50))}))
      .result(),
    PostingResult::Posted);

  // The split hand is a group ref, the round is a generic game_round link.
  const PostingOutcome settled =
    ledger.post(draft(LedgerOperation::PokerHandSettled,
                      UpdateBalanceReason::WinLoss,
                      {operations::transfer(seatAccount, bankAccount, strong<PositiveCents>(10), strong<ledger_api::GroupRef>("split-1")),
                       operations::transfer(bankAccount, seatAccount, strong<PositiveCents>(20), strong<ledger_api::GroupRef>("split-2"))},
                      {operations::getGameRoundLink(strong<ledger_api::ExternalRefId>("bj-round-1"))}));

  ASSERT_EQ(settled.result(), PostingResult::Posted) << test::refusalWords(settled);
  EXPECT_EQ(test::CheckedReads{ledger}.getBalance(seatAccount), 60);
  Reconciler reconciler(*catalog, *storage, *storage);
  EXPECT_TRUE(isClean(reconciler.run(test::testReconcileOptions())));
}

TEST(Engine, ConcurrentTransfersConserveMoney)
{
  MemoryLedger memoryLedger;
  constexpr std::uint64_t kPlayers = 6;
  for (std::uint64_t player = 1; player <= kPlayers; ++player)
  {
    memoryLedger.fund(player, 1000);
  }

  std::vector<std::thread> threads;
  std::atomic<std::uint32_t> posted{0};
  for (std::uint32_t t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [&memoryLedger, &posted, t]() noexcept
      {
        std::mt19937 random(t);
        for (std::uint32_t i = 0; i < 500; ++i)
        {
          const std::uint64_t from = random() % kPlayers + 1;
          const std::uint64_t to   = random() % kPlayers + 1;
          if (from == to)
          {
            continue;
          }

          if (memoryLedger.ledger.post(p2pSpec(from, to, static_cast<std::int64_t>(random() % 50) + 1)).result() == PostingResult::Posted)
          {
            ++posted;
          }
        }
      });
  }

  for (std::thread& thread : threads)
  {
    thread.join();
  }

  std::int64_t total = 0;
  for (std::uint64_t player = 1; player <= kPlayers; ++player)
  {
    total += memoryLedger.available(player).value();
  }

  EXPECT_EQ(total, static_cast<std::int64_t>(kPlayers) * 1000);
  EXPECT_GT(posted.load(), 1000u);
  const ReconcileReport report = memoryLedger.reconcile();
  EXPECT_TRUE(isClean(report)) << test::findingsText(report);
}
