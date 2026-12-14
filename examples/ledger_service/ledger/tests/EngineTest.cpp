#include "AccountFlowValidator.hpp"
#include "AccountTypeDefValidator.hpp"
#include "JournalEntryDataValidator.hpp"
#include "LinkTypeDefValidator.hpp"
#include "OwnerTypeDefValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PromoCreditedValidator.hpp"
#include "RefTypeDefValidator.hpp"
#include "TemplateDefValidator.hpp"
#include "generated/cpp/types/CatalogCode.hpp"
#include "generated/cpp/types/CatalogNotes.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/BalanceView.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/Planner.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/engine/Ledger.hpp"
#include "ledger/reconcile/IsClean.hpp"
#include "ledger/reconcile/Reconciler.hpp"
#include "ledger/storage/MemoryStorage.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/P2pSpec.hpp"
#include "support/Reads.hpp"
#include "support/RequestJson.hpp"
#include "support/TestAccess.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestMoney.hpp"
#include "support/TestOptions.hpp"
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

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using ledger::test::availableAccount;
using ledger::test::kEur;
using ledger::test::kUsd;
using ledger::test::MemoryLedger;
using ledger::test::must;
using ledger::test::p2p;
using ledger::test::strong;

namespace
{

// `spec` with its draft's fields changed by `change` (its planner kept).
JournalEntrySpec changed(const JournalEntrySpec& spec, const std::function<void(JournalEntryDraft::Fields&)>& change) noexcept
{
  auto fields = spec.fields();
  change(fields);
  return must(templates::journalEntrySpec(fields, spec.planner));
}

// A journal entry of `templ` (version 1) for `reason`: these transfers and links, or none and the
// planner, which may read `reads`.
JournalEntrySpec draft(const JournalTemplate templ,
                       const UpdateBalanceReason reason,
                       std::vector<TransferLine> transfers,
                       std::vector<JournalEntryLink> links = {},
                       std::vector<Account> reads          = {},
                       Planner planner                     = nullptr) noexcept
{
  return must(templates::journalEntrySpec(
    {
      .template_id      = templ,
      .template_version = version1(),
      .reason_id        = reason,
      .links            = std::move(links),
      .transfers        = std::move(transfers),
      .reads            = std::move(reads),
    },
    std::move(planner)));
}

// A P2pTransferred whose transfers the planner decides, reading `reads`.
JournalEntrySpec plannedEntry(std::vector<Account> reads, Planner planner) noexcept
{
  return draft(JournalTemplate::P2pTransferred, UpdateBalanceReason::TransferMoneyP2P, {}, {}, std::move(reads), std::move(planner));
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
                              const std::optional<RefType>& ref,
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

TemplateDef templateDef(const JournalTemplate id, const std::string& code, const std::vector<std::pair<AccountType, AccountType>>& flows) noexcept
{
  std::vector<AccountFlow> allowed;
  for (const auto& [from, to] : flows)
  {
    allowed.push_back(test::make<AccountFlowValidator>({
      .from_type_id = from,
      .to_type_id   = to,
    }));
  }
  return test::make<TemplateDefValidator>({
    .template_id      = id,
    .template_version = version1(),
    .code             = strong<ledger_api::CatalogCode>(code),
    .flows            = allowed,
    .requires_actor   = false,
    .enabled          = true,
  });
}

} // namespace

TEST(Engine, PostsTransfersAndDerivesPostings)
{
  MemoryLedger m;
  m.fund(1, 100);
  const auto round = templates::gameRoundLink(strong<ledger_api::RefId>("r1"));
  const auto spec  = changed(p2p(1, 2, 30, "t1"),
                            [&round](JournalEntryDraft::Fields& f) noexcept
                            {
                              f.links = {round};
                            });
  const auto out   = m.ledger.post(spec);
  ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
  EXPECT_EQ(m.available(1), 70);
  EXPECT_EQ(m.available(2), 30);
  EXPECT_EQ(test::balanceAfter(out, availableAccount(1)), 70);
  ASSERT_EQ(out.transfers().size(), 1u);

  const auto e = m.journalEntry(out);
  ASSERT_TRUE(e);
  EXPECT_EQ(JournalEntryDataValidator::toJournalTemplateRef(*e), v1(JournalTemplate::P2pTransferred));
  EXPECT_EQ(test::plain(e->idempotency_key()), "t1");
  ASSERT_EQ(e->links().size(), 1u);
  ASSERT_EQ(e->transfers().size(), 1u);
  ASSERT_EQ(e->postings().size(), 2u);
  const auto* const debit  = test::modelAt(e->postings(), 0);
  const auto* const credit = test::modelAt(e->postings(), 1);
  ASSERT_TRUE(debit && credit);
  EXPECT_EQ(debit->amount().value(), -30);
  EXPECT_EQ(debit->balance_after().value(), 70);
  EXPECT_EQ(debit->seq().value(), 2u); // seq 1 was the funding
  EXPECT_EQ(credit->amount().value(), 30);
  EXPECT_EQ(credit->seq().value(), 1u);
  EXPECT_EQ(m.journalEntriesByLink(round).size(), 1u);
  EXPECT_TRUE(isClean(m.reconcile()));
}

TEST(Engine, InsufficientFundsWritesNothing)
{
  MemoryLedger m;
  m.fund(1, 10);
  const auto out = m.ledger.post(p2p(1, 2, 11, "t"));
  EXPECT_EQ(out.result(), PostingResult::InsufficientFunds);
  EXPECT_EQ(m.available(1), 10);
  EXPECT_FALSE(m.account(availableAccount(2))) << "lazily created account rolled back";
  EXPECT_FALSE(m.journalEntry(strong<JournalEntryId>(2))) << "only the funding entry exists";
  // The key is free again: a later valid request with it succeeds.
  m.fund(1, 5);
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 11, "t")).result(), PostingResult::Posted);
}

TEST(Engine, IdempotencyReturnsTheOriginalEntry)
{
  MemoryLedger m;
  m.fund(1, 100);
  const auto first = m.ledger.post(p2p(1, 2, 30, "same"));
  const auto again = m.ledger.post(p2p(1, 2, 30, "same"));
  EXPECT_EQ(again.result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(again.journal_entry_id(), first.journal_entry_id());
  EXPECT_EQ(m.available(1), 70) << "posted once";

  const auto conflict = m.ledger.post(p2p(1, 2, 31, "same"));
  EXPECT_EQ(conflict.result(), PostingResult::IdempotencyConflict);
  EXPECT_EQ(conflict.journal_entry_id(), first.journal_entry_id());
  EXPECT_EQ(m.available(1), 70);
}

TEST(Engine, NegativeAllowedOnlyWhereTheTypeSaysSo)
{
  MemoryLedger m;
  // house_bonus_expense may go negative (it is the source of promo money).
  const auto out = m.ledger.post(templates::promo::credited(test::request<PromoCreditedValidator>(
    R"({"player_id":1,"idempotency_key":"p1","reason_id":19,"campaign_id":"welcome","funds":)" + test::fundsJson(kEur, 50) + "}")));
  ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
  EXPECT_EQ(m.balance(templates::houseBonusExpenseAccount(kEur, strong<ledger_api::RefId>("welcome"))), -50);
}

TEST(Engine, ClosedAccountsRejectPostings)
{
  MemoryLedger m;
  m.fund(1, 10);
  m.fund(2, 1);
  ASSERT_EQ(m.ledger.post(p2p(2, 1, 1)).result(), PostingResult::Posted);
  EXPECT_EQ(m.ledger.closeAccount(availableAccount(2)), PostingResult::Posted);
  EXPECT_EQ(m.ledger.closeAccount(availableAccount(2)), PostingResult::AlreadyPosted) << "idempotent";
  EXPECT_EQ(m.ledger.closeAccount(availableAccount(1)), PostingResult::PreconditionFailed) << "balance not 0";
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 5)).result(), PostingResult::AccountClosed);
  EXPECT_EQ(m.available(1), 11);
}

TEST(Engine, CloseAfterRequiresZeroBalance)
{
  MemoryLedger m;
  m.fund(1, 10);
  const auto closing = changed(p2p(1, 2, 4),
                               [](JournalEntryDraft::Fields& f) noexcept
                               {
                                 f.close_after = {availableAccount(1)};
                               });
  EXPECT_EQ(m.ledger.post(closing).result(), PostingResult::PreconditionFailed);
  const auto emptying = changed(closing,
                                [](JournalEntryDraft::Fields& f) noexcept
                                {
                                  f.transfers = {templates::transfer(availableAccount(1), availableAccount(2), strong<PositiveCents>(10))};
                                });
  ASSERT_EQ(m.ledger.post(emptying).result(), PostingResult::Posted);
  EXPECT_EQ(test::statusOf(m.account(availableAccount(1))), AccountStatus::Closed);
}

TEST(Engine, PlannerDecidesOnLockedBalances)
{
  MemoryLedger m;
  m.fund(1, 40);
  // Move half of whatever player 1 has; a transfer of 0 is none.
  const auto out = m.ledger.post(plannedEntry({availableAccount(1), availableAccount(2)},
                                              [](const BalanceView& v) noexcept
                                              {
                                                return templates::moves(
                                                  {templates::transferIfAny(availableAccount(1), availableAccount(2), v.balance(availableAccount(1)) / 2),
                                                   templates::transferIfAny(availableAccount(2), availableAccount(1), 0)});
                                              }));
  ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
  EXPECT_EQ(m.available(1), 20);
  EXPECT_EQ(out.transfers().size(), 1u);
}

TEST(Engine, PlannerRejectionsAndMisuse)
{
  MemoryLedger m;
  m.fund(1, 40);
  const auto out = m.ledger.post(plannedEntry({availableAccount(1)},
                                              [](const BalanceView&) noexcept
                                              {
                                                return rejected("not today");
                                              }));
  EXPECT_EQ(out.result(), PostingResult::PreconditionFailed);
  EXPECT_EQ(test::words(out), "not today");

  const auto undeclaredRead = plannedEntry({availableAccount(1)},
                                           [](const BalanceView& v) noexcept
                                           {
                                             v.balance(availableAccount(3)); // not declared → not locked
                                             return ledger::planned({});
                                           });
  EXPECT_EQ(m.ledger.post(undeclaredRead).result(), PostingResult::Invalid);

  const auto undeclaredTarget =
    plannedEntry({availableAccount(1)},
                 [](const BalanceView&) noexcept
                 {
                   return ledger::planned({templates::transfer(availableAccount(1), availableAccount(9), strong<PositiveCents>(1))});
                 });
  EXPECT_EQ(m.ledger.post(undeclaredTarget).result(), PostingResult::Invalid);

  const auto none = m.ledger.post(plannedEntry({availableAccount(1)},
                                               [](const BalanceView&) noexcept
                                               {
                                                 return ledger::planned({});
                                               }));
  EXPECT_EQ(none.result(), PostingResult::NothingToPost) << "a planner that moves nothing is not an error";
  EXPECT_FALSE(none.journal_entry_id());
  EXPECT_EQ(m.available(1), 40);
}

TEST(Engine, ReversalMirrorsOnceAndOnlyOnce)
{
  MemoryLedger m;
  m.fund(1, 100);
  const auto out = m.ledger.post(p2p(1, 2, 30, "x"));
  ASSERT_TRUE(out.journal_entry_id()) << test::words(out);
  const JournalEntryId posted = *out.journal_entry_id();
  const auto rev              = m.ledger.reverse(posted, UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test"));
  ASSERT_EQ(rev.result(), PostingResult::Posted) << test::words(rev);
  ASSERT_TRUE(rev.journal_entry_id());
  const JournalEntryId reversal = *rev.journal_entry_id();
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.available(2), 0);
  const auto e = m.journalEntry(reversal);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->reverses_journal_entry_id(), posted);
  EXPECT_EQ(e->reason_id(), UpdateBalanceReason::ManualBalanceEdit);

  const auto again = m.ledger.reverse(posted, UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test"));
  EXPECT_EQ(again.result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(again.journal_entry_id(), reversal);
  EXPECT_EQ(m.ledger.reverse(reversal, UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test")).result(), PostingResult::Invalid)
    << "no reversal of a reversal";
  EXPECT_EQ(m.ledger.reverse(strong<JournalEntryId>(12345), UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test")).result(), PostingResult::Invalid);
  EXPECT_TRUE(isClean(m.reconcile()));
}

TEST(Engine, ReversalFailsWhenTheMoneyIsGone)
{
  MemoryLedger m;
  m.fund(1, 100);
  const auto out = m.ledger.post(p2p(1, 2, 30));
  ASSERT_TRUE(out.journal_entry_id()) << test::words(out);
  ASSERT_EQ(m.ledger.post(p2p(2, 3, 30)).result(), PostingResult::Posted);
  EXPECT_EQ(m.ledger.reverse(*out.journal_entry_id(), UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test")).result(),
            PostingResult::InsufficientFunds);
}

TEST(Engine, MultiMoneyConfigEntryBalancesPerMoneyConfig)
{
  MemoryLedger m;
  m.fund(1, 100, kEur);
  m.fund(1, 100, kUsd);
  const auto s = draft(JournalTemplate::P2pTransferred,
                       UpdateBalanceReason::TransferMoneyP2P,
                       {templates::transfer(availableAccount(1, kEur), availableAccount(2, kEur), strong<PositiveCents>(10)),
                        templates::transfer(availableAccount(1, kUsd), availableAccount(2, kUsd), strong<PositiveCents>(20))});
  ASSERT_EQ(m.ledger.post(s).result(), PostingResult::Posted);
  EXPECT_EQ(m.available(2, kUsd), 20);
  EXPECT_TRUE(isClean(m.reconcile()));
}

TEST(Engine, RetriesDeadlocksThenGivesUp)
{
  MemoryLedger m;
  m.fund(1, 100);
  m.storage->injectRetryableFailures(2);
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 1)).result(), PostingResult::Posted);
  m.storage->injectRetryableFailures(10);
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 1)).result(), PostingResult::Unavailable); // nothing posted
  EXPECT_EQ(m.available(2), 1);
}

TEST(Engine, PostInTransactionLeavesCommitToTheCaller)
{
  MemoryLedger m;
  m.fund(1, 100);
  {
    const auto begun     = m.storage->begin();
    const auto* const tx = valueOf(begun);
    ASSERT_TRUE(tx && *tx);
    ASSERT_EQ(m.ledger.postInTransaction(**tx, p2p(1, 2, 10)).result(), PostingResult::Posted);
    EXPECT_FALSE((*tx)->rollback());
  }
  EXPECT_EQ(m.available(2), 0);
  {
    const auto begun     = m.storage->begin();
    const auto* const tx = valueOf(begun);
    ASSERT_TRUE(tx && *tx);
    ASSERT_EQ(m.ledger.postInTransaction(**tx, p2p(1, 2, 10)).result(), PostingResult::Posted);
    ASSERT_EQ(m.ledger.postInTransaction(**tx, p2p(2, 3, 4)).result(), PostingResult::Posted);
    EXPECT_FALSE((*tx)->commit());
  }
  EXPECT_EQ(m.available(2), 6);
  EXPECT_EQ(m.available(3), 4);
}

TEST(Engine, BalancesOfOwner)
{
  MemoryLedger m;
  m.fund(1, 100);
  m.fund(1, 7, kUsd);
  ASSERT_EQ(m.ledger
              .post(templates::poker::boughtIn(test::request<PokerBoughtInValidator>(
                R"({"player_id":1,"idempotency_key":"b","reason_id":12,"table_id":"t1","funds":)" + test::fundsJson(kEur, 40) + "}")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(m.balancesOf(OwnerType::Player, 1).size(), 3u);
  const auto eur = m.balancesOf(OwnerType::Player, 1, kEur);
  ASSERT_EQ(eur.size(), 2u);
  Amount total = 0;
  for (const auto& b : eur)
  {
    total += b.balance().value();
  }
  EXPECT_EQ(total, 100);
}

// The engine is game-agnostic: it knows only the catalog it is given. A catalog that gives the
// spec's values other meanings (here a seat and a dealer bank for a card game) works the same; a new
// game's own values start in the YAML enums.
TEST(Engine, WorksOnAnyCatalog)
{
  const auto catalog = std::make_shared<Catalog>();
  catalog->addOwnerType(ownerTypeDef(OwnerType::Player, "player", true));
  catalog->addOwnerType(ownerTypeDef(OwnerType::House, "house", false));
  catalog->addRefType(test::make<RefTypeDefValidator>({
    .id   = RefType::GameSession,
    .code = strong<ledger_api::CatalogCode>("seat"),
  }));
  catalog->addLinkType(test::make<LinkTypeDefValidator>({
    .id   = LinkType::GameRound,
    .code = strong<ledger_api::CatalogCode>("game_round"),
  }));
  catalog->addAccountType(accountTypeDef(AccountType::PlayerAvailable, "cash", OwnerType::Player, std::nullopt, false, "Cash"));
  catalog->addAccountType(accountTypeDef(AccountType::PlayerInPlay, "seat", OwnerType::Player, RefType::GameSession, false, "Chips at a seat"));
  catalog->addAccountType(accountTypeDef(AccountType::HouseRake, "dealer_bank", OwnerType::House, std::nullopt, true, "House bank"));
  catalog->addAccountType(accountTypeDef(AccountType::HouseOpeningBalance, "opening", OwnerType::House, std::nullopt, true, "Opening"));
  catalog->addTemplate(templateDef(JournalTemplate::BalanceOpened, "fund", {{AccountType::HouseOpeningBalance, AccountType::PlayerAvailable}}));
  catalog->addTemplate(templateDef(JournalTemplate::PokerBoughtIn, "sit", {{AccountType::PlayerAvailable, AccountType::PlayerInPlay}}));
  catalog->addTemplate(templateDef(
    JournalTemplate::PokerHandSettled, "settle", {{AccountType::PlayerInPlay, AccountType::HouseRake}, {AccountType::HouseRake, AccountType::PlayerInPlay}}));
  ASSERT_TRUE(catalog->ok()) << test::firstError(*catalog);

  const auto storage = std::make_shared<MemoryStorage>();
  Ledger ledger(catalog, storage, test::options());
  // This catalog's accounts aren't the standard chart's: no account builder names them.
  const Account seatAccount = test::anyAccount(AccountType::PlayerInPlay, 1, kEur, "shoe-7:seat-2");
  const Account bankAccount = test::anyAccount(AccountType::HouseRake, 0, kEur);
  ASSERT_EQ(ledger
              .post(draft(JournalTemplate::BalanceOpened,
                          UpdateBalanceReason::Initial,
                          {templates::transfer(test::anyAccount(AccountType::HouseOpeningBalance, 0, kEur), availableAccount(1), strong<PositiveCents>(100))}))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(ledger
              .post(draft(
                JournalTemplate::PokerBoughtIn, UpdateBalanceReason::BuyIn, {templates::transfer(availableAccount(1), seatAccount, strong<PositiveCents>(50))}))
              .result(),
            PostingResult::Posted);
  // The split hand is a group ref, the round is a generic game_round link.
  const auto settled = ledger.post(draft(JournalTemplate::PokerHandSettled,
                                         UpdateBalanceReason::WinLoss,
                                         {templates::transfer(seatAccount, bankAccount, strong<PositiveCents>(10), strong<ledger_api::GroupRef>("split-1")),
                                          templates::transfer(bankAccount, seatAccount, strong<PositiveCents>(20), strong<ledger_api::GroupRef>("split-2"))},
                                         {templates::gameRoundLink(strong<ledger_api::RefId>("bj-round-1"))}));
  ASSERT_EQ(settled.result(), PostingResult::Posted) << test::words(settled);
  EXPECT_EQ(test::Reads{ledger}.balance(seatAccount), 60);

  Reconciler r(*catalog, *storage);
  EXPECT_TRUE(isClean(r.run()));
}

TEST(Engine, ConcurrentTransfersConserveMoney)
{
  MemoryLedger m;
  constexpr std::uint64_t kPlayers = 6;
  for (std::uint64_t p = 1; p <= kPlayers; ++p)
  {
    m.fund(p, 1000);
  }
  std::vector<std::thread> threads;
  std::atomic<std::uint32_t> posted{0};
  for (std::uint32_t t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [&m, &posted, t]() noexcept
      {
        std::mt19937 rng(t);
        for (std::uint32_t i = 0; i < 500; ++i)
        {
          const std::uint64_t a = rng() % kPlayers + 1;
          const std::uint64_t b = rng() % kPlayers + 1;
          if (a == b)
          {
            continue;
          }
          if (m.ledger.post(p2p(a, b, static_cast<Amount>(rng() % 50) + 1)).result() == PostingResult::Posted)
          {
            ++posted;
          }
        }
      });
  }
  for (auto& th : threads)
  {
    th.join();
  }
  Amount total = 0;
  for (std::uint64_t p = 1; p <= kPlayers; ++p)
  {
    total += m.available(p);
  }
  EXPECT_EQ(total, static_cast<Amount>(kPlayers) * 1000);
  EXPECT_GT(posted.load(), 1000u);
  const auto report = m.reconcile();
  EXPECT_TRUE(isClean(report)) << test::describe(report);
}
