#include "BalanceAdjustedValidator.hpp"
#include "ledger/core/validation.h"
#include "test_support.h"

#include <fstream>
#include <sstream>
#include <utility>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using ledger::test::kEur;
using ledger::test::kUsd;

namespace
{

JournalEntrySpec p2p(Amount amount, OwnerId from = 1, OwnerId to = 2)
{
  JournalEntrySpec s = templates::makeSpec(JournalTemplate::P2pTransferred, test::meta());
  s.transfers.push_back(
    TransferSpec{playerKey(AccountType::PlayerAvailable, from, kEur), playerKey(AccountType::PlayerAvailable, to, kEur), amount, std::nullopt});
  return s;
}

} // namespace

TEST(Catalog, KeyShapeFollowsAccountType)
{
  auto c = standardCatalog();
  EXPECT_FALSE(c->checkKeyShape(playerKey(AccountType::PlayerAvailable, 5, kEur)));
  EXPECT_TRUE(c->checkKeyShape(playerKey(AccountType::PlayerAvailable, 0, kEur))) << "player types need an owner";
  EXPECT_TRUE(c->checkKeyShape(playerKey(AccountType::PlayerAvailable, 5, kEur, "x"))) << "available takes no ref";
  EXPECT_TRUE(c->checkKeyShape(playerKey(AccountType::PlayerInPlay, 5, kEur))) << "in_play needs a game session";
  EXPECT_FALSE(c->checkKeyShape(playerKey(AccountType::PlayerInPlay, 5, kEur, "table-1")));
  EXPECT_TRUE(c->checkKeyShape(AccountKey{
    .type  = AccountType::HouseRake,
    .owner = 9,
    .unit  = kEur,
    .ref   = "0",
  }))
    << "house types have no owner id";
  const Catalog empty;
  EXPECT_TRUE(empty.checkKeyShape(playerKey(AccountType::PlayerAvailable, 1, kEur))) << "a type the catalog doesn't describe";
}

TEST(Catalog, RejectsDuplicatesAndDanglingReferences)
{
  // Registering returns the error and the catalog keeps it: a ledger refuses to post on it.
  const auto c = standardCatalog();
  ASSERT_TRUE(c->ok()) << test::firstError(*c);
  EXPECT_TRUE(c->addAccountType({
    .id        = AccountType::PlayerAvailable,
    .code      = "dup",
    .ownerType = OwnerType::Player,
  }))
    << "duplicate id";
  Catalog fresh;
  fresh.addOwnerType({
    .id         = OwnerType::Player,
    .code       = "player",
    .hasOwnerId = true,
  });
  fresh.addAccountType({
    .id        = AccountType::PlayerAvailable,
    .code      = "player_available",
    .ownerType = OwnerType::Player,
  });
  EXPECT_TRUE(fresh.addAccountType({
    .id        = AccountType::PlayerInPlay,
    .code      = "player_available",
    .ownerType = OwnerType::Player,
  }))
    << "duplicate code";
  EXPECT_TRUE(fresh.addAccountType({
    .id        = AccountType::HouseRake,
    .code      = "x",
    .ownerType = OwnerType::House,
  }))
    << "unknown owner type";
  EXPECT_TRUE(fresh.addTemplate({
    .ref   = v1(JournalTemplate::P2pTransferred),
    .code  = "bad",
    .flows = {{AccountType::PlayerAvailable, AccountType::HouseRake}},
  }))
    << "a flow to a type the catalog doesn't have";
  EXPECT_EQ(fresh.errors().size(), 3u);
  EXPECT_FALSE(fresh.ok());
  EXPECT_EQ(Ledger(std::make_shared<Catalog>(fresh), std::make_shared<MemoryStorage>()).post(p2p(10)).result, PostingResult::Invalid)
    << "a catalog with errors posts nothing";
}

TEST(Validation, AcceptsAWellFormedSpec)
{
  auto c = standardCatalog();
  EXPECT_EQ(validateSpec(*c, p2p(10)), std::nullopt);
}

TEST(Validation, RejectsBadTransfers)
{
  auto c = standardCatalog();
  EXPECT_TRUE(validateSpec(*c, p2p(0)));
  EXPECT_TRUE(validateSpec(*c, p2p(-5)));
  EXPECT_TRUE(validateSpec(*c, p2p(5, 1, 1))) << "same account";

  auto crossing                = p2p(5);
  auto* const crossingTransfer = boxpp::firstOf(crossing.transfers);
  ASSERT_TRUE(crossingTransfer);
  crossingTransfer->to.unit = kUsd;
  EXPECT_TRUE(validateSpec(*c, crossing)) << "transfer must stay in one unit";

  auto wrongFlow                = p2p(5);
  auto* const wrongFlowTransfer = boxpp::firstOf(wrongFlow.transfers);
  ASSERT_TRUE(wrongFlowTransfer);
  wrongFlowTransfer->to = houseKey(AccountType::HouseRake, kEur, "0");
  auto err              = validateSpec(*c, wrongFlow);
  ASSERT_TRUE(err);
  EXPECT_NE(err->find("does not allow"), std::string::npos) << *err;

  auto empty = templates::makeSpec(JournalTemplate::P2pTransferred, test::meta());
  EXPECT_TRUE(validateSpec(*c, empty));
}

TEST(Validation, ChecksTemplatePolicy)
{
  auto c     = standardCatalog();
  auto spec  = p2p(5);
  spec.templ = {JournalTemplate::P2pTransferred, 2};
  EXPECT_TRUE(validateSpec(*c, spec)) << "unknown template version";

  c->restrictReasons(v1(JournalTemplate::P2pTransferred), {UpdateBalanceReason::CasinoRollback});
  EXPECT_TRUE(validateSpec(*c, p2p(5)));
  auto ok   = p2p(5);
  ok.reason = UpdateBalanceReason::CasinoRollback;
  EXPECT_FALSE(validateSpec(*c, ok));

  c->restrictServices(v1(JournalTemplate::P2pTransferred), {"account"});
  EXPECT_TRUE(validateSpec(*c, ok)) << "service not allowed";
  ok.service = "account";
  EXPECT_FALSE(validateSpec(*c, ok));

  c->setTemplateEnabled(v1(JournalTemplate::P2pTransferred), false);
  EXPECT_TRUE(validateSpec(*c, ok)) << "kill switch";
}

TEST(Validation, ManualTemplatesNeedActorAndComment)
{
  auto c = standardCatalog();
  // The entry's actor and comment are the posting's (`meta`): without them it is refused.
  const auto request   = test::request<BalanceAdjustedValidator>(R"({"player_id":1,"idempotency_key":"k","reason_id":2,"funds":)" + test::fundsJson(kEur, 10) +
                                                               R"(,"actor":"admin:7","comment":"support ticket 42"})");
  const auto anonymous = templates::balance::adjusted(test::meta(), request);
  ASSERT_TRUE(anonymous.ok());
  EXPECT_TRUE(validateSpec(*c, *anonymous.value));
  const auto adjustment = templates::balance::adjusted(test::staff(), request);
  ASSERT_TRUE(adjustment.ok());
  EXPECT_FALSE(validateSpec(*c, *adjustment.value));
}

TEST(Validation, ChecksLinks)
{
  auto c    = standardCatalog();
  auto spec = p2p(5);
  const Catalog noLinks;
  spec.links = {Link{
    .type = LinkType::GameRound,
    .ref  = "x",
  }};
  EXPECT_TRUE(validateSpec(noLinks, spec)) << "a link type the catalog doesn't describe";
  spec.links = {Link{LinkType::GameRound, ""}};
  EXPECT_TRUE(validateSpec(*c, spec));
  spec.links = {Link{LinkType::GameRound, "h1"}, Link{LinkType::GameRound, "h1"}};
  EXPECT_TRUE(validateSpec(*c, spec));
  spec.links = {Link{LinkType::GameRound, "h1"}, Link{LinkType::GameSession, "t1"}};
  EXPECT_FALSE(validateSpec(*c, spec));
}

TEST(RequestHash, StableAndSensitive)
{
  auto a = p2p(5), b = p2p(5);
  EXPECT_EQ(requestHash(a), requestHash(b));
  EXPECT_EQ(requestHash(a).size(), 16u);
  b.links = {Link{LinkType::GameRound, "h"}};
  EXPECT_NE(requestHash(a), requestHash(b));
  EXPECT_NE(requestHash(p2p(5)), requestHash(p2p(6)));
  auto c         = p2p(5);
  c.plannerInput = "x";
  EXPECT_NE(requestHash(a), requestHash(c));
  // Links are hashed as a set: order doesn't matter.
  auto d = p2p(5), e = p2p(5);
  d.links = {Link{LinkType::GameRound, "h"}, Link{LinkType::GameSession, "t"}};
  e.links = {Link{LinkType::GameSession, "t"}, Link{LinkType::GameRound, "h"}};
  EXPECT_EQ(requestHash(d), requestHash(e));
}

TEST(Chart, SeedMigrationMatchesCatalog)
{
  std::ifstream in(std::string(LEDGER_MIGRATIONS_DIR) + "/20261205100001_standard_chart.sql");
  ASSERT_TRUE(in) << "seed migration missing";
  std::stringstream file;
  file << in.rdbuf();
  EXPECT_EQ(file.str(), seedSql(*standardCatalog())) << "the chart's seed migration is out of date: regenerate it with ledger_seed_sql";
}

TEST(Chart, EnumCatalogMigrationMatchesTheEnums)
{
  std::ifstream in(std::string(LEDGER_MIGRATIONS_DIR) + "/20261212120001_enum_catalog_values.sql");
  ASSERT_TRUE(in) << "enum catalog migration missing";
  std::stringstream file;
  file << in.rdbuf();
  EXPECT_EQ(file.str(), enumCatalogSql()) << "the enum catalog migration is out of date: regenerate it with ledger_seed_sql --enums";
}

TEST(Chart, EveryAccountTypeHasNotes)
{
  auto catalog = standardCatalog();
  for (const auto& [id, def] : catalog->accountTypes())
  {
    EXPECT_FALSE(def.notes.empty()) << def.code;
  }
}

// AccountKey::toString is part of idempotency keys (opening balance, restore): its format must not
// change once used in production.
TEST(Types, ToStringFormatIsStable)
{
  EXPECT_EQ(kEur.toString(), "1/978");
  EXPECT_EQ(playerKey(AccountType::PlayerAvailable, 5, kEur).toString(), "type=1 owner=5 unit=1/978");
  EXPECT_EQ(playerKey(AccountType::PlayerInPlay, 5, kEur, "t1").toString(), "type=3 owner=5 unit=1/978 ref=t1");
  EXPECT_EQ(ledger_api::toStringStd(PostingResult::IdempotencyConflict), "IdempotencyConflict");
}
