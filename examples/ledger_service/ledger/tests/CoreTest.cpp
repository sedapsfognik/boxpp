#include "AccountFlowValidator.hpp"
#include "AccountTypeDefValidator.hpp"
#include "BalanceAdjustedValidator.hpp"
#include "OwnerTypeDefValidator.hpp"
#include "TemplateDefValidator.hpp"
#include "generated/cpp/types/CatalogCode.hpp"
#include "generated/cpp/types/CatalogNotes.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/RequestHash.hpp"
#include "ledger/core/StableText.hpp"
#include "ledger/core/Validation.hpp"
#include "ledger/engine/Ledger.hpp"
#include "ledger/storage/MemoryStorage.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/ChartSql.hpp"
#include "ledger/templates/chart/StandardCatalog.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/P2pSpec.hpp"
#include "support/RequestJson.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestMoney.hpp"
#include "support/TestOptions.hpp"
#include "support/TestValues.hpp"

#include <cstdint>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using ledger::test::availableAccount;
using ledger::test::kEur;
using ledger::test::kUsd;
using ledger::test::must;
using ledger::test::strong;

namespace
{

// The service the tests post as (test::options()).
ServiceName service() noexcept
{
  return strong<ServiceName>("test");
}

// `amount` from player `from`'s available EUR to `to`'s.
JournalEntrySpec p2p(const Amount amount, const std::uint64_t from = 1, const std::uint64_t to = 2) noexcept
{
  return test::p2p(from, to, amount);
}

// `spec` with its draft's fields changed by `change` (its planner kept).
JournalEntrySpec changed(const JournalEntrySpec& spec, const std::function<void(JournalEntryDraft::Fields&)>& change) noexcept
{
  auto fields = spec.fields();
  change(fields);
  return must(templates::journalEntrySpec(fields, spec.planner));
}

// `spec` with these links.
JournalEntrySpec linked(const JournalEntrySpec& spec, const std::vector<JournalEntryLink>& links) noexcept
{
  return changed(spec,
                 [&links](JournalEntryDraft::Fields& f) noexcept
                 {
                   f.links = links;
                 });
}

// A link of `type` to `ref`, of any type the catalog may or may not describe.
JournalEntryLink link(const LinkType type, const std::string& ref) noexcept
{
  return templates::link(type, strong<ledger_api::LinkRef>(ref));
}

// Any account of `type` in EUR, whatever its shape (the catalog checks the shape).
Account accountOf(const AccountType type, const std::uint64_t owner, const std::string& ref = {}) noexcept
{
  return test::anyAccount(type, owner, kEur, ref);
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

AccountTypeDef accountTypeDef(const AccountType id, const std::string& code, const OwnerType owner) noexcept
{
  return test::make<AccountTypeDefValidator>({
    .id             = id,
    .code           = strong<ledger_api::CatalogCode>(code),
    .owner_type_id  = owner,
    .allow_negative = false,
    .notes          = strong<ledger_api::CatalogNotes>(""),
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

TEST(Catalog, AccountShapeFollowsAccountType)
{
  const auto c = standardCatalog();
  EXPECT_FALSE(c->checkAccountShape(accountOf(AccountType::PlayerAvailable, 5)));
  EXPECT_TRUE(c->checkAccountShape(accountOf(AccountType::PlayerAvailable, 0))) << "player types need an owner";
  EXPECT_TRUE(c->checkAccountShape(accountOf(AccountType::PlayerAvailable, 5, "x"))) << "available takes no ref";
  EXPECT_TRUE(c->checkAccountShape(accountOf(AccountType::PlayerInPlay, 5))) << "in_play needs a game session";
  EXPECT_FALSE(c->checkAccountShape(accountOf(AccountType::PlayerInPlay, 5, "table-1")));
  EXPECT_TRUE(c->checkAccountShape(accountOf(AccountType::HouseRake, 9, "0"))) << "house types have no owner id";
  const Catalog empty;
  EXPECT_TRUE(empty.checkAccountShape(accountOf(AccountType::PlayerAvailable, 1))) << "a type the catalog doesn't describe";
}

TEST(Catalog, RejectsDuplicatesAndDanglingReferences)
{
  // Registering returns the error and the catalog keeps it: a ledger refuses to post on it.
  const auto c = standardCatalog();
  ASSERT_TRUE(c->ok()) << test::firstError(*c);
  EXPECT_TRUE(c->addAccountType(accountTypeDef(AccountType::PlayerAvailable, "dup", OwnerType::Player))) << "duplicate id";
  Catalog fresh;
  fresh.addOwnerType(ownerTypeDef(OwnerType::Player, "player", true));
  fresh.addAccountType(accountTypeDef(AccountType::PlayerAvailable, "player_available", OwnerType::Player));
  EXPECT_TRUE(fresh.addAccountType(accountTypeDef(AccountType::PlayerInPlay, "player_available", OwnerType::Player))) << "duplicate code";
  EXPECT_TRUE(fresh.addAccountType(accountTypeDef(AccountType::HouseRake, "x", OwnerType::House))) << "unknown owner type";
  EXPECT_TRUE(fresh.addTemplate(templateDef(JournalTemplate::P2pTransferred, "bad", {{AccountType::PlayerAvailable, AccountType::HouseRake}})))
    << "a flow to a type the catalog doesn't have";
  EXPECT_EQ(fresh.errors().size(), 3u);
  EXPECT_FALSE(fresh.ok());
  EXPECT_EQ(Ledger(std::make_shared<Catalog>(fresh), std::make_shared<MemoryStorage>(), test::options()).post(p2p(10)).result(), PostingResult::Invalid)
    << "a catalog with errors posts nothing";
}

TEST(Validation, AcceptsAWellFormedSpec)
{
  const auto c = standardCatalog();
  EXPECT_EQ(validateSpec(*c, p2p(10), service()), std::nullopt);
}

TEST(Validation, RejectsBadTransfers)
{
  const auto c = standardCatalog();
  // An amount of 0 or less isn't a transfer: TransferLine's PositiveCents refuses it before any check.
  EXPECT_FALSE(templates::transfer(availableAccount(1), availableAccount(2), 0).ok());
  EXPECT_FALSE(templates::transfer(availableAccount(1), availableAccount(2), -5).ok());
  EXPECT_TRUE(validateSpec(*c, p2p(5, 1, 1), service())) << "same account";

  const auto crossing = changed(p2p(5),
                                [](JournalEntryDraft::Fields& f) noexcept
                                {
                                  f.transfers = {templates::transfer(availableAccount(1), availableAccount(2, kUsd), strong<PositiveCents>(5))};
                                });
  EXPECT_TRUE(validateSpec(*c, crossing, service())) << "transfer must stay in one money config";

  const auto wrongFlow = changed(p2p(5),
                                 [](JournalEntryDraft::Fields& f) noexcept
                                 {
                                   f.transfers = {templates::transfer(availableAccount(1), templates::houseRakeAccount(kEur, 0), strong<PositiveCents>(5))};
                                 });
  const auto err       = validateSpec(*c, wrongFlow, service());
  ASSERT_TRUE(err);
  EXPECT_NE(err->find("does not allow"), std::string::npos) << *err;

  const auto empty = must(templates::journalEntrySpec({
    .template_id      = JournalTemplate::P2pTransferred,
    .template_version = version1(),
    .reason_id        = UpdateBalanceReason::TransferMoneyP2P,
  }));
  EXPECT_TRUE(validateSpec(*c, empty, service()));
}

TEST(Validation, ChecksTemplatePolicy)
{
  const auto c        = standardCatalog();
  const auto version2 = changed(p2p(5),
                                [](JournalEntryDraft::Fields& f) noexcept
                                {
                                  f.template_version = strong<TemplateVersion>(2);
                                });
  EXPECT_TRUE(validateSpec(*c, version2, service())) << "unknown template version";

  c->restrictReasons(v1(JournalTemplate::P2pTransferred), {UpdateBalanceReason::CasinoRollback});
  EXPECT_TRUE(validateSpec(*c, p2p(5), service()));
  const auto ok = changed(p2p(5),
                          [](JournalEntryDraft::Fields& f) noexcept
                          {
                            f.reason_id = UpdateBalanceReason::CasinoRollback;
                          });
  EXPECT_FALSE(validateSpec(*c, ok, service()));

  // The posting service is the engine's (LedgerOptions), not the journal entry's.
  const ServiceName account = strong<ServiceName>("account");
  c->restrictServices(v1(JournalTemplate::P2pTransferred), {account});
  EXPECT_TRUE(validateSpec(*c, ok, service())) << "service not allowed";
  EXPECT_FALSE(validateSpec(*c, ok, account));

  c->setTemplateEnabled(v1(JournalTemplate::P2pTransferred), false);
  EXPECT_TRUE(validateSpec(*c, ok, account)) << "kill switch";
}

TEST(Validation, ManualTemplatesNeedActorAndComment)
{
  const auto c = standardCatalog();
  // The entry's actor and comment are the request's: the request refuses to go without them, and the
  // chart refuses a journal entry of the template that has none.
  const std::string fields = R"({"player_id":1,"idempotency_key":"k","reason_id":2,"funds":)" + test::fundsJson(kEur, 10);
  EXPECT_FALSE(BalanceAdjustedValidator::create<boxpp::NlohmannJsonReader>(fields + "}").model);
  const auto request    = test::request<BalanceAdjustedValidator>(fields + R"(,"actor":"admin:7","comment":"support ticket 42"})");
  const auto adjustment = templates::balance::adjusted(request);
  ASSERT_TRUE(adjustment.ok()) << adjustment.error;
  EXPECT_FALSE(validateSpec(*c, *adjustment.value, service()));
  const auto anonymous = changed(*adjustment.value,
                                 [](JournalEntryDraft::Fields& f) noexcept
                                 {
                                   f.actor   = std::nullopt;
                                   f.comment = std::nullopt;
                                 });
  EXPECT_TRUE(validateSpec(*c, anonymous, service()));
}

TEST(Validation, ChecksLinks)
{
  const auto c = standardCatalog();
  const Catalog noLinks;
  EXPECT_TRUE(validateSpec(noLinks, linked(p2p(5), {link(LinkType::GameRound, "x")}), service())) << "a link type the catalog doesn't describe";
  EXPECT_FALSE(ledger_api::LinkRef::create("").value) << "a link without a ref";
  EXPECT_TRUE(validateSpec(*c, linked(p2p(5), {link(LinkType::GameRound, "h1"), link(LinkType::GameRound, "h1")}), service()));
  EXPECT_FALSE(validateSpec(*c, linked(p2p(5), {link(LinkType::GameRound, "h1"), link(LinkType::GameSession, "t1")}), service()));
}

TEST(RequestHash, StableAndSensitive)
{
  const auto a = p2p(5);
  const auto b = p2p(5);
  EXPECT_EQ(requestHash(a, service()), requestHash(b, service()));
  EXPECT_EQ(requestHash(a, service()).size(), 16u);
  EXPECT_NE(requestHash(a, service()), requestHash(linked(b, {link(LinkType::GameRound, "h")}), service()));
  EXPECT_NE(requestHash(p2p(5), service()), requestHash(p2p(6), service()));
  const auto withInput = changed(p2p(5),
                                 [](JournalEntryDraft::Fields& f) noexcept
                                 {
                                   f.planner_input = "x";
                                 });
  EXPECT_NE(requestHash(a, service()), requestHash(withInput, service()));
  EXPECT_NE(requestHash(a, service()), requestHash(a, strong<ServiceName>("account"))) << "the posting service is part of the request";
  // Links are hashed as a set: order doesn't matter.
  const auto d = linked(p2p(5), {link(LinkType::GameRound, "h"), link(LinkType::GameSession, "t")});
  const auto e = linked(p2p(5), {link(LinkType::GameSession, "t"), link(LinkType::GameRound, "h")});
  EXPECT_EQ(requestHash(d, service()), requestHash(e, service()));
}

TEST(Chart, SeedMigrationMatchesCatalog)
{
  std::ifstream in(std::string(LEDGER_MIGRATIONS_DIR) + "/20261205100001_standard_chart.sql");
  ASSERT_TRUE(in) << "seed migration missing";
  std::stringstream file;
  file << in.rdbuf();
  EXPECT_EQ(file.str(), seedSql(*standardCatalog())) << "the chart's seed migration is out of date: regenerate it with ledger_seed_sql";
}

TEST(Chart, ChartNotesMigrationMatchesCatalog)
{
  std::ifstream in(std::string(LEDGER_MIGRATIONS_DIR) + "/20261213120000_chart_notes.sql");
  ASSERT_TRUE(in) << "chart notes migration missing";
  std::stringstream file;
  file << in.rdbuf();
  EXPECT_EQ(file.str(), chartNotesSql(*standardCatalog())) << "the chart notes migration is out of date: regenerate it with ledger_seed_sql --notes";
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
  const auto catalog = standardCatalog();
  for (const auto& [id, def] : catalog->accountTypes())
  {
    EXPECT_FALSE(def.notes().value().empty()) << def.code().value();
  }
}

// stableText(Account) is part of idempotency keys (opening balance, restore): its format must not change
// once used in production. "unit=" stays, though the ledger calls it a money config now: changing it
// would change stored keys.
TEST(Types, ToTextFormatIsStable)
{
  EXPECT_EQ(stableText(kEur), "1/978");
  EXPECT_EQ(stableText(availableAccount(5)), "type=1 owner=5 unit=1/978");
  EXPECT_EQ(stableText(templates::playerInPlayAccount(strong<ledger_api::PlayerId>(5), kEur, strong<ledger_api::RefId>("t1"))),
            "type=3 owner=5 unit=1/978 ref=t1");
  EXPECT_EQ(ledger_api::toStringStd(PostingResult::IdempotencyConflict), "IdempotencyConflict");
}
