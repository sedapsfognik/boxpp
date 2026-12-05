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
  JournalEntrySpec s = templates::makeSpec(tpl::P2PTransfer, test::meta());
  s.transfers.push_back(TransferSpec{ playerKey(acct::PlayerAvailable, from, kEur), playerKey(acct::PlayerAvailable, to, kEur), amount, std::nullopt });
  return s;
}

} // namespace

TEST(Catalog, KeyShapeFollowsAccountType)
{
  auto c = standardCatalog();
  EXPECT_FALSE(c->checkKeyShape(playerKey(acct::PlayerAvailable, 5, kEur)));
  EXPECT_TRUE(c->checkKeyShape(playerKey(acct::PlayerAvailable, 0, kEur))) << "player types need an owner";
  EXPECT_TRUE(c->checkKeyShape(playerKey(acct::PlayerAvailable, 5, kEur, "x"))) << "available takes no ref";
  EXPECT_TRUE(c->checkKeyShape(playerKey(acct::PlayerInPlay, 5, kEur))) << "in_play needs a game session";
  EXPECT_FALSE(c->checkKeyShape(playerKey(acct::PlayerInPlay, 5, kEur, "table-1")));
  EXPECT_TRUE(c->checkKeyShape(AccountKey{ acct::HouseRake, 9, kEur, "0" })) << "house types have no owner id";
  EXPECT_TRUE(c->checkKeyShape(AccountKey{ 999, 1, kEur, "" })) << "unknown type";
}

TEST(Catalog, RejectsDuplicatesAndDanglingReferences)
{
  auto c = standardCatalog();
  EXPECT_THROW(c->addAccountType({ acct::PlayerAvailable, "dup", owner::Player, std::nullopt, false, "" }), std::invalid_argument);
  EXPECT_THROW(c->addAccountType({ 200, "player_available", owner::Player, std::nullopt, false, "" }), std::invalid_argument);
  EXPECT_THROW(c->addAccountType({ 201, "x", 99, std::nullopt, false, "" }), std::invalid_argument);
  TemplateDef t;
  t.ref   = { 200, 1 };
  t.code  = "bad";
  t.flows = { { acct::PlayerAvailable, 999 } };
  EXPECT_THROW(c->addTemplate(t), std::invalid_argument);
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

  auto crossing                 = p2p(5);
  crossing.transfers[0].to.unit = kUsd;
  EXPECT_TRUE(validateSpec(*c, crossing)) << "transfer must stay in one unit";

  auto wrongFlow            = p2p(5);
  wrongFlow.transfers[0].to = houseKey(acct::HouseRake, kEur, "0");
  auto err                  = validateSpec(*c, wrongFlow);
  ASSERT_TRUE(err);
  EXPECT_NE(err->find("does not allow"), std::string::npos) << *err;

  auto empty = templates::makeSpec(tpl::P2PTransfer, test::meta());
  EXPECT_TRUE(validateSpec(*c, empty));
}

TEST(Validation, ChecksTemplatePolicy)
{
  auto c     = standardCatalog();
  auto spec  = p2p(5);
  spec.templ = { tpl::P2PTransfer, 2 };
  EXPECT_TRUE(validateSpec(*c, spec)) << "unknown template version";

  c->restrictReasons(tpl::v1(tpl::P2PTransfer), { 77 });
  EXPECT_TRUE(validateSpec(*c, p2p(5)));
  auto ok   = p2p(5);
  ok.reason = 77;
  EXPECT_FALSE(validateSpec(*c, ok));

  c->restrictServices(tpl::v1(tpl::P2PTransfer), { "account" });
  EXPECT_TRUE(validateSpec(*c, ok)) << "service not allowed";
  ok.service = "account";
  EXPECT_FALSE(validateSpec(*c, ok));

  c->setTemplateEnabled(tpl::v1(tpl::P2PTransfer), false);
  EXPECT_TRUE(validateSpec(*c, ok)) << "kill switch";
}

TEST(Validation, ManualTemplatesNeedActorAndComment)
{
  auto c    = standardCatalog();
  auto spec = templates::ops::manualAdjustment(test::meta(), 1, kEur, 10, "k");
  EXPECT_TRUE(validateSpec(*c, spec));
  spec = templates::ops::manualAdjustment(test::staff(), 1, kEur, 10, "k");
  EXPECT_FALSE(validateSpec(*c, spec));
}

TEST(Validation, ChecksLinks)
{
  auto c     = standardCatalog();
  auto spec  = p2p(5);
  spec.links = { Link{ 999, "x" } };
  EXPECT_TRUE(validateSpec(*c, spec));
  spec.links = { Link{ link::GameRound, "" } };
  EXPECT_TRUE(validateSpec(*c, spec));
  spec.links = { Link{ link::GameRound, "h1" }, Link{ link::GameRound, "h1" } };
  EXPECT_TRUE(validateSpec(*c, spec));
  spec.links = { Link{ link::GameRound, "h1" }, Link{ link::GameSession, "t1" } };
  EXPECT_FALSE(validateSpec(*c, spec));
}

TEST(RequestHash, StableAndSensitive)
{
  auto a = p2p(5), b = p2p(5);
  EXPECT_EQ(requestHash(a), requestHash(b));
  EXPECT_EQ(requestHash(a).size(), 16u);
  b.links = { Link{ link::GameRound, "h" } };
  EXPECT_NE(requestHash(a), requestHash(b));
  EXPECT_NE(requestHash(p2p(5)), requestHash(p2p(6)));
  auto c         = p2p(5);
  c.plannerInput = "x";
  EXPECT_NE(requestHash(a), requestHash(c));
  // Links are hashed as a set: order doesn't matter.
  auto d = p2p(5), e = p2p(5);
  d.links = { Link{ link::GameRound, "h" }, Link{ link::GameSession, "t" } };
  e.links = { Link{ link::GameSession, "t" }, Link{ link::GameRound, "h" } };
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

TEST(Chart, ProtocolEnumsMatchCatalog)
{
  // The service's API numbers account types and templates by the chart's ids.
  for (const auto& [file, expected] : { std::pair{ std::string("AccountType.yaml"), accountTypeEnumYaml(*standardCatalog()) },
                                        std::pair{ std::string("JournalTemplate.yaml"), journalTemplateEnumYaml(*standardCatalog()) } })
  {
    std::ifstream in(std::string(LEDGER_PROTOCOL_ENUMS_DIR) + "/" + file);
    ASSERT_TRUE(in) << file << " missing";
    std::stringstream text;
    text << in.rdbuf();
    EXPECT_EQ(text.str(), expected) << file << " is out of date: regenerate it with ledger_protocol_enums";
  }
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
  EXPECT_EQ(playerKey(acct::PlayerAvailable, 5, kEur).toString(), "type=1 owner=5 unit=1/978");
  EXPECT_EQ(playerKey(acct::PlayerInPlay, 5, kEur, "t1").toString(), "type=3 owner=5 unit=1/978 ref=t1");
  EXPECT_STREQ(toString(PostResult::IdempotencyConflict), "IdempotencyConflict");
}
