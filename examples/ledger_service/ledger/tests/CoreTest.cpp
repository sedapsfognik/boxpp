#include "AccountFlowValidator.hpp"
#include "AccountTypeDefValidator.hpp"
#include "BalanceAdjustedValidator.hpp"
#include "LedgerOperationDefValidator.hpp"
#include "OwnerTypeDefValidator.hpp"
#include "generated/cpp/enums/PaymentProviderConversions.hpp"
#include "generated/cpp/types/CatalogCode.hpp"
#include "generated/cpp/types/CatalogNotes.hpp"
#include "ledger/core/AsCents.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/JsonText.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/RequestHash.hpp"
#include "ledger/core/Validation.hpp"
#include "ledger/engine/Ledger.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/ChartSql.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/chart/ShardCount.hpp"
#include "ledger/operations/chart/StandardCatalog.hpp"
#include "ledger/operations/other/OtherOperations.hpp"
#include "ledger/storage/MemoryStorage.hpp"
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
using ledger::test::p2pSpec;
using ledger::test::strong;

namespace
{

// The service the tests post as (test::testOptions()).
ServiceName service() noexcept
{
  return strong<ServiceName>("test");
}

// `spec` with its draft's fields changed by `change` (its planner kept).
JournalEntrySpec changed(const JournalEntrySpec& spec, const std::function<void(JournalEntryDraft::Fields&)>& change) noexcept
{
  JournalEntryDraft::Fields fields = spec.fields();
  change(fields);
  return must(operations::journalEntrySpec(fields, spec.planner));
}

// `spec` with these links.
JournalEntrySpec linked(const JournalEntrySpec& spec, const std::vector<JournalEntryLink>& links) noexcept
{
  return changed(spec,
                 [&links](JournalEntryDraft::Fields& fields) noexcept
                 {
                   fields.links = links;
                 });
}

// A link of `type` to `ref`, of any type the catalog may or may not describe.
JournalEntryLink link(const LinkType type, const std::string& ref) noexcept
{
  return operations::link(type, strong<ledger_api::LinkRef>(ref));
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

LedgerOperationDef operationDef(const LedgerOperation id, const std::string& code, const std::vector<std::pair<AccountType, AccountType>>& flows) noexcept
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

TEST(Catalog, AccountShapeFollowsAccountType)
{
  const std::shared_ptr<Catalog> catalog = standardCatalog();
  EXPECT_FALSE(catalog->checkAccountShape(accountOf(AccountType::PlayerAvailable, 5)));
  EXPECT_TRUE(catalog->checkAccountShape(accountOf(AccountType::PlayerAvailable, 0))) << "player types need an owner";
  EXPECT_TRUE(catalog->checkAccountShape(accountOf(AccountType::PlayerAvailable, 5, "x"))) << "available takes no ref";
  EXPECT_TRUE(catalog->checkAccountShape(accountOf(AccountType::PlayerInPlay, 5))) << "in_play needs a game session";
  EXPECT_FALSE(catalog->checkAccountShape(accountOf(AccountType::PlayerInPlay, 5, "table-1")));
  EXPECT_TRUE(catalog->checkAccountShape(accountOf(AccountType::HouseRake, 9, "0"))) << "house types have no owner id";
  const Catalog empty;
  EXPECT_TRUE(empty.checkAccountShape(accountOf(AccountType::PlayerAvailable, 1))) << "a type the catalog doesn't describe";
}

TEST(Catalog, RejectsDuplicatesAndDanglingReferences)
{
  // Registering returns the error and the catalog keeps it: a ledger refuses to post on it.
  const std::shared_ptr<Catalog> catalog = standardCatalog();
  ASSERT_TRUE(catalog->ok()) << test::firstError(*catalog);
  EXPECT_TRUE(catalog->addAccountType(accountTypeDef(AccountType::PlayerAvailable, "dup", OwnerType::Player))) << "duplicate id";
  Catalog fresh;
  fresh.addOwnerType(ownerTypeDef(OwnerType::Player, "player", true));
  fresh.addAccountType(accountTypeDef(AccountType::PlayerAvailable, "player_available", OwnerType::Player));
  EXPECT_TRUE(fresh.addAccountType(accountTypeDef(AccountType::PlayerInPlay, "player_available", OwnerType::Player))) << "duplicate code";
  EXPECT_TRUE(fresh.addAccountType(accountTypeDef(AccountType::HouseRake, "x", OwnerType::House))) << "unknown owner type";
  EXPECT_TRUE(fresh.addOperation(operationDef(LedgerOperation::P2pTransferred, "bad", {{AccountType::PlayerAvailable, AccountType::HouseRake}})))
    << "a flow to a type the catalog doesn't have";
  EXPECT_EQ(fresh.errors().size(), 3u);
  EXPECT_FALSE(fresh.ok());
  EXPECT_EQ(Ledger(std::make_shared<Catalog>(fresh), std::make_shared<MemoryStorage>(), test::testOptions()).post(p2pSpec(1, 2, 10)).result(),
            PostingResult::Invalid)
    << "a catalog with errors posts nothing";
}

TEST(Validation, AcceptsAWellFormedSpec)
{
  const std::shared_ptr<Catalog> catalog = standardCatalog();
  EXPECT_EQ(validateSpec(*catalog, p2pSpec(1, 2, 10), service()), std::nullopt);
}

TEST(Validation, RejectsBadTransfers)
{
  const std::shared_ptr<Catalog> catalog = standardCatalog();
  // An amount of 0 or less isn't a transfer: TransferLine's PositiveCents refuses it before any check.
  EXPECT_FALSE(operations::transfer(availableAccount(1), availableAccount(2), asCents(0)).ok());
  EXPECT_FALSE(operations::transfer(availableAccount(1), availableAccount(2), asCents(-5)).ok());
  EXPECT_TRUE(validateSpec(*catalog, p2pSpec(1, 1, 5), service())) << "same account";

  const JournalEntrySpec crossing =
    changed(p2pSpec(1, 2, 5),
            [](JournalEntryDraft::Fields& fields) noexcept
            {
              fields.transfers = {operations::transfer(availableAccount(1), availableAccount(2, kUsd), strong<PositiveCents>(5))};
            });
  EXPECT_TRUE(validateSpec(*catalog, crossing, service())) << "transfer must stay in one money config";

  const JournalEntrySpec wrongFlow =
    changed(p2pSpec(1, 2, 5),
            [](JournalEntryDraft::Fields& fields) noexcept
            {
              fields.transfers = {
                operations::transfer(availableAccount(1), operations::houseRakeAccount(kEur, strong<ExternalRefId>("hand-1")), strong<PositiveCents>(5))};
            });
  const std::optional<std::string> error = validateSpec(*catalog, wrongFlow, service());
  ASSERT_TRUE(error);
  EXPECT_NE(error->find("does not allow"), std::string::npos) << *error;

  const JournalEntrySpec empty = must(operations::journalEntrySpec({
    .operation_id      = LedgerOperation::P2pTransferred,
    .operation_version = version1(),
    .reason_id         = UpdateBalanceReason::TransferMoneyP2P,
  }));
  EXPECT_TRUE(validateSpec(*catalog, empty, service()));
}

TEST(Validation, ChecksOperationPolicy)
{
  const std::shared_ptr<Catalog> catalog = standardCatalog();
  const JournalEntrySpec version2        = changed(p2pSpec(1, 2, 5),
                                            [](JournalEntryDraft::Fields& fields) noexcept
                                            {
                                              fields.operation_version = strong<LedgerOperationVersion>(2);
                                            });
  EXPECT_TRUE(validateSpec(*catalog, version2, service())) << "unknown operation version";

  catalog->restrictReasons(version1Of(LedgerOperation::P2pTransferred), {UpdateBalanceReason::CasinoRollback});
  EXPECT_TRUE(validateSpec(*catalog, p2pSpec(1, 2, 5), service()));
  const JournalEntrySpec allowedReason = changed(p2pSpec(1, 2, 5),
                                                 [](JournalEntryDraft::Fields& fields) noexcept
                                                 {
                                                   fields.reason_id = UpdateBalanceReason::CasinoRollback;
                                                 });
  EXPECT_FALSE(validateSpec(*catalog, allowedReason, service()));

  // The posting service is the engine's (LedgerOptions), not the journal entry's.
  const ServiceName account = strong<ServiceName>("account");
  catalog->restrictServices(version1Of(LedgerOperation::P2pTransferred), {account});
  EXPECT_TRUE(validateSpec(*catalog, allowedReason, service())) << "service not allowed";
  EXPECT_FALSE(validateSpec(*catalog, allowedReason, account));

  catalog->setOperationEnabled(version1Of(LedgerOperation::P2pTransferred), false);
  EXPECT_TRUE(validateSpec(*catalog, allowedReason, account)) << "kill switch";
}

TEST(Validation, ManualOperationsNeedActorAndComment)
{
  const std::shared_ptr<Catalog> catalog = standardCatalog();
  // The entry's actor and comment are the request's: the request refuses to go without them, and the
  // chart refuses a journal entry of the operation that has none.
  const std::string withoutActor = R"({"player_id":1,"idempotency_key":"k","reason_id":2,"funds":)" + test::fundsJson(kEur, 10);
  EXPECT_FALSE(BalanceAdjustedValidator::create<boxpp::NlohmannJsonReader>(withoutActor + "}").model);
  const BalanceAdjusted request             = test::request<BalanceAdjustedValidator>(withoutActor + R"(,"actor":"admin:7","comment":"support ticket 42"})");
  const Result<JournalEntrySpec> adjustment = operations::balance::adjusted(request);
  ASSERT_TRUE(adjustment.ok()) << adjustment.error;
  EXPECT_FALSE(validateSpec(*catalog, *adjustment.value, service()));
  const JournalEntrySpec anonymous = changed(*adjustment.value,
                                             [](JournalEntryDraft::Fields& fields) noexcept
                                             {
                                               fields.actor   = std::nullopt;
                                               fields.comment = std::nullopt;
                                             });
  EXPECT_TRUE(validateSpec(*catalog, anonymous, service()));
}

TEST(Validation, ChecksLinks)
{
  const std::shared_ptr<Catalog> catalog = standardCatalog();
  const Catalog noLinks;
  EXPECT_TRUE(validateSpec(noLinks, linked(p2pSpec(1, 2, 5), {link(LinkType::GameRound, "x")}), service())) << "a link type the catalog doesn't describe";
  EXPECT_FALSE(ledger_api::LinkRef::create("").value) << "a link without a ref";
  EXPECT_TRUE(validateSpec(*catalog, linked(p2pSpec(1, 2, 5), {link(LinkType::GameRound, "h1"), link(LinkType::GameRound, "h1")}), service()));
  EXPECT_FALSE(validateSpec(*catalog, linked(p2pSpec(1, 2, 5), {link(LinkType::GameRound, "h1"), link(LinkType::GameSession, "t1")}), service()));
}

TEST(RequestHash, StableAndSensitive)
{
  const JournalEntrySpec first = p2pSpec(1, 2, 5);
  const JournalEntrySpec same  = p2pSpec(1, 2, 5);
  EXPECT_EQ(requestHash(first, service()), requestHash(same, service()));
  EXPECT_EQ(requestHash(first, service()).size(), 16u);
  EXPECT_NE(requestHash(first, service()), requestHash(linked(same, {link(LinkType::GameRound, "h")}), service()));
  EXPECT_NE(requestHash(p2pSpec(1, 2, 5), service()), requestHash(p2pSpec(1, 2, 6), service()));
  const JournalEntrySpec withInput = changed(p2pSpec(1, 2, 5),
                                             [](JournalEntryDraft::Fields& fields) noexcept
                                             {
                                               fields.planner_input = "x";
                                             });
  EXPECT_NE(requestHash(first, service()), requestHash(withInput, service()));
  EXPECT_NE(requestHash(first, service()), requestHash(first, strong<ServiceName>("account"))) << "the posting service is part of the request";
  // Links are hashed as a set: order doesn't matter.
  const JournalEntrySpec linksInOneOrder   = linked(p2pSpec(1, 2, 5), {link(LinkType::GameRound, "h"), link(LinkType::GameSession, "t")});
  const JournalEntrySpec linksInOtherOrder = linked(p2pSpec(1, 2, 5), {link(LinkType::GameSession, "t"), link(LinkType::GameRound, "h")});
  EXPECT_EQ(requestHash(linksInOneOrder, service()), requestHash(linksInOtherOrder, service()));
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
  const std::shared_ptr<Catalog> catalog = standardCatalog();
  for (const auto& [id, definition] : catalog->accountTypes())
  {
    EXPECT_FALSE(definition.notes().value().empty()) << definition.code().value();
  }
}

// The shard counts (chart::shardCount): a hand's rake and its points share a shard, only a type that
// takes a ref is sharded, and the longest aggregator id with the largest clearing shard is still a ref.
TEST(Chart, ShardCountsFitTheirAccounts)
{
  EXPECT_EQ(shardCount(AccountType::HouseRake), shardCount(AccountType::HouseRakePointsIssuer));
  const std::shared_ptr<Catalog> catalog = standardCatalog();
  for (const auto& [id, definition] : catalog->accountTypes())
  {
    EXPECT_GE(shardCount(id), 1u) << definition.code().value();
    EXPECT_TRUE(shardCount(id) == 1 || definition.ref_type_id().has_value()) << definition.code().value() << " is sharded but takes no ref";
  }
  const std::string longestAggregator(61, 'a');
  EXPECT_TRUE(AggregatorId::create(longestAggregator).value.has_value());
  EXPECT_FALSE(AggregatorId::create(longestAggregator + "a").value.has_value()) << "AggregatorId grew: check the clearing ref still fits";
  const std::string longestRef = longestAggregator + ":" + std::to_string(shardCount(AccountType::CasinoAggregatorClearing) - 1);
  EXPECT_TRUE(AccountRef::create(longestRef).value.has_value()) << longestRef.size() << " characters";
  for (const PaymentProvider provider : ledger_api::allValues<PaymentProvider>())
  {
    const std::string clearingRef = ledger_api::toStringStd(provider) + ":" + std::to_string(shardCount(AccountType::PspClearing) - 1);
    EXPECT_TRUE(AccountRef::create(clearingRef).value.has_value()) << clearingRef;
  }
}

// jsonText(Account) is in error words and planner inputs, and Account::digest() in idempotency keys
// (opening balance, restore): the same account always gives the same text and the same digest.
TEST(Types, JsonTextNeverChanges)
{
  EXPECT_EQ(jsonText(kEur), R"({"currency_id":978,"money_type_id":1})");
  EXPECT_EQ(jsonText(availableAccount(5)), R"({"currency_id":978,"money_type_id":1,"owner_id":5,"ref":"","type_id":1})");
  EXPECT_EQ(jsonText(operations::playerInPlayAccount(strong<ledger_api::PlayerId>(5), kEur, strong<ledger_api::ExternalRefId>("t1"))),
            R"({"currency_id":978,"money_type_id":1,"owner_id":5,"ref":"t1","type_id":3})");
  EXPECT_EQ(availableAccount(5).digest(), availableAccount(5).digest());
  EXPECT_EQ(availableAccount(5).digest().size(), 16u);
  EXPECT_NE(availableAccount(5).digest(), availableAccount(6).digest());
  EXPECT_EQ(ledger_api::toStringStd(PostingResult::IdempotencyConflict), "IdempotencyConflict");
}
