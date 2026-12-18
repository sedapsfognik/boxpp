#include "AccountFlowValidator.hpp"
#include "AccountTypeDefValidator.hpp"
#include "BalanceAdjustedValidator.hpp"
#include "LedgerOperationDefValidator.hpp"
#include "OwnerTypeDefValidator.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/types/CatalogCode.hpp"
#include "generated/cpp/types/CatalogNotes.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/Catalog.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/RequestHash.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/ChartSql.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/chart/ShardCount.hpp"
#include "logic/operations/chart/StandardCatalog.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"
#include "storage/engine/Ledger.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryStorage.hpp"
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
  return must(operations::getJournalEntrySpec(fields, spec.planner));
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
JournalEntryLink getLink(const LinkType type, const std::string& ref) noexcept
{
  return operations::getLink(type, strong<ledger_api::LinkRef>(ref));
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

TEST(Catalog, AccountShapeFollowsAccountType)
{
  const std::shared_ptr<Catalog> standardCatalog = getStandardCatalog();
  EXPECT_FALSE(standardCatalog->checkAccountShape(accountOf(AccountType::PlayerAvailable, 5)));
  EXPECT_TRUE(standardCatalog->checkAccountShape(accountOf(AccountType::PlayerAvailable, 0))) << "player types need an owner";
  EXPECT_TRUE(standardCatalog->checkAccountShape(accountOf(AccountType::PlayerAvailable, 5, "x"))) << "available takes no ref";
  EXPECT_TRUE(standardCatalog->checkAccountShape(accountOf(AccountType::PlayerInPlay, 5))) << "in_play needs a game session";
  EXPECT_FALSE(standardCatalog->checkAccountShape(accountOf(AccountType::PlayerInPlay, 5, "table-1")));
  EXPECT_TRUE(standardCatalog->checkAccountShape(accountOf(AccountType::HouseRake, 9, "0"))) << "house types have no owner id";
  const Catalog empty;
  EXPECT_TRUE(empty.checkAccountShape(accountOf(AccountType::PlayerAvailable, 1))) << "a type the catalog doesn't describe";
}

TEST(Catalog, RejectsDuplicatesAndDanglingReferences)
{
  // Registering returns the error and the catalog keeps it: a ledger refuses to post on it.
  const std::shared_ptr<Catalog> standardCatalog = getStandardCatalog();
  ASSERT_TRUE(standardCatalog->ok()) << test::firstError(*standardCatalog);
  EXPECT_TRUE(standardCatalog->addAccountType(accountTypeDef(AccountType::PlayerAvailable, "dup", OwnerType::Player))) << "duplicate id";
  Catalog fresh;
  fresh.addOwnerType(ownerTypeDef(OwnerType::Player, "player", true));
  fresh.addAccountType(accountTypeDef(AccountType::PlayerAvailable, "player_available", OwnerType::Player));
  EXPECT_TRUE(fresh.addAccountType(accountTypeDef(AccountType::PlayerInPlay, "player_available", OwnerType::Player))) << "duplicate code";
  EXPECT_TRUE(fresh.addAccountType(accountTypeDef(AccountType::HouseRake, "x", OwnerType::House))) << "unknown owner type";
  EXPECT_TRUE(fresh.addOperation(getOperationDef(LedgerOperation::P2pTransferred, "bad", {{AccountType::PlayerAvailable, AccountType::HouseRake}})))
    << "a flow to a type the catalog doesn't have";
  EXPECT_EQ(fresh.getErrors().size(), 3u);
  EXPECT_FALSE(fresh.ok());
  EXPECT_EQ(Ledger(std::make_shared<Catalog>(fresh), std::make_shared<MemoryStorage>(), test::testOptions()).post(p2pSpec(1, 2, 10)).result(),
            PostingResult::Invalid)
    << "a catalog with errors posts nothing";
}

TEST(Validation, AcceptsAWellFormedSpec)
{
  const std::shared_ptr<Catalog> standardCatalog = getStandardCatalog();
  EXPECT_EQ(standardCatalog->check(p2pSpec(1, 2, 10), service()), std::nullopt);
}

TEST(Validation, RejectsBadTransfers)
{
  const std::shared_ptr<Catalog> standardCatalog = getStandardCatalog();
  // An amount of 0 or less isn't a transfer: TransferLine's PositiveCents refuses it before any check.
  EXPECT_FALSE(operations::transfer(availableAccount(1), availableAccount(2), asCents(0)).ok());
  EXPECT_FALSE(operations::transfer(availableAccount(1), availableAccount(2), asCents(-5)).ok());
  EXPECT_TRUE(standardCatalog->check(p2pSpec(1, 1, 5), service())) << "same account";

  const JournalEntrySpec crossing =
    changed(p2pSpec(1, 2, 5),
            [](JournalEntryDraft::Fields& fields) noexcept
            {
              fields.transfers = {operations::transfer(availableAccount(1), availableAccount(2, kUsd), strong<PositiveCents>(5))};
            });

  EXPECT_TRUE(standardCatalog->check(crossing, service())) << "transfer must stay in one money config";

  const JournalEntrySpec wrongFlow =
    changed(p2pSpec(1, 2, 5),
            [](JournalEntryDraft::Fields& fields) noexcept
            {
              fields.transfers = {
                operations::transfer(availableAccount(1), operations::getHouseRakeAccount(kEur, strong<ExternalRefId>("hand-1")), strong<PositiveCents>(5))};
            });

  const std::optional<std::string> error = standardCatalog->check(wrongFlow, service());
  ASSERT_TRUE(error);
  EXPECT_NE(error->find("does not allow"), std::string::npos) << *error;

  const JournalEntrySpec empty = must(operations::getJournalEntrySpec({
    .operation_id      = LedgerOperation::P2pTransferred,
    .operation_version = version1(),
    .reason_id         = UpdateBalanceReason::TransferMoneyP2P,
  }));

  EXPECT_TRUE(standardCatalog->check(empty, service()));
}

TEST(Validation, ChecksOperationPolicy)
{
  const std::shared_ptr<Catalog> standardCatalog = getStandardCatalog();

  const JournalEntrySpec version2 = changed(p2pSpec(1, 2, 5),
                                            [](JournalEntryDraft::Fields& fields) noexcept
                                            {
                                              fields.operation_version = strong<LedgerOperationVersion>(2);
                                            });

  EXPECT_TRUE(standardCatalog->check(version2, service())) << "unknown operation version";

  standardCatalog->restrictReasons(version1Of(LedgerOperation::P2pTransferred), {UpdateBalanceReason::CasinoRollback});
  EXPECT_TRUE(standardCatalog->check(p2pSpec(1, 2, 5), service()));

  const JournalEntrySpec allowedReason = changed(p2pSpec(1, 2, 5),
                                                 [](JournalEntryDraft::Fields& fields) noexcept
                                                 {
                                                   fields.reason_id = UpdateBalanceReason::CasinoRollback;
                                                 });

  EXPECT_FALSE(standardCatalog->check(allowedReason, service()));

  // The posting service is the engine's (LedgerOptions), not the journal entry's.
  const ServiceName account = strong<ServiceName>("account");
  standardCatalog->restrictServices(version1Of(LedgerOperation::P2pTransferred), {account});
  EXPECT_TRUE(standardCatalog->check(allowedReason, service())) << "service not allowed";
  EXPECT_FALSE(standardCatalog->check(allowedReason, account));

  standardCatalog->setOperationEnabled(version1Of(LedgerOperation::P2pTransferred), false);
  EXPECT_TRUE(standardCatalog->check(allowedReason, account)) << "kill switch";
}

TEST(Validation, ManualOperationsNeedActorAndComment)
{
  const std::shared_ptr<Catalog> standardCatalog = getStandardCatalog();
  // The entry's actor and comment are the request's: the request refuses to go without them, and the
  // chart refuses a journal entry of the operation that has none.
  const std::string withoutActor = R"({"player_id":1,"idempotency_key":"k","reason_id":2,"funds":)" + test::fundsJson(kEur, 10);
  EXPECT_FALSE(BalanceAdjustedValidator::create<boxpp::NlohmannJsonReader>(withoutActor + "}").model);
  const BalanceAdjusted request             = test::request<BalanceAdjustedValidator>(withoutActor + R"(,"actor":"admin:7","comment":"support ticket 42"})");
  const Result<JournalEntrySpec> adjustment = LedgerService::planBalanceAdjusted(request);
  ASSERT_TRUE(adjustment.ok()) << adjustment.error;
  EXPECT_FALSE(standardCatalog->check(*adjustment.value, service()));

  const JournalEntrySpec anonymous = changed(*adjustment.value,
                                             [](JournalEntryDraft::Fields& fields) noexcept
                                             {
                                               fields.actor   = std::nullopt;
                                               fields.comment = std::nullopt;
                                             });

  EXPECT_TRUE(standardCatalog->check(anonymous, service()));
}

TEST(Validation, ChecksLinks)
{
  const std::shared_ptr<Catalog> standardCatalog = getStandardCatalog();
  const Catalog noLinks;
  EXPECT_TRUE(noLinks.check(linked(p2pSpec(1, 2, 5), {getLink(LinkType::GameRound, "x")}), service())) << "a link type the catalog doesn't describe";
  EXPECT_FALSE(ledger_api::LinkRef::create("").value) << "a link without a ref";
  EXPECT_TRUE(standardCatalog->check(linked(p2pSpec(1, 2, 5), {getLink(LinkType::GameRound, "h1"), getLink(LinkType::GameRound, "h1")}), service()));
  EXPECT_FALSE(standardCatalog->check(linked(p2pSpec(1, 2, 5), {getLink(LinkType::GameRound, "h1"), getLink(LinkType::GameSession, "t1")}), service()));
}

TEST(RequestHash, StableAndSensitive)
{
  const JournalEntrySpec first = p2pSpec(1, 2, 5);
  const JournalEntrySpec same  = p2pSpec(1, 2, 5);
  EXPECT_EQ(requestHash(first, service()), requestHash(same, service()));
  EXPECT_EQ(requestHash(first, service()).size(), 16u);
  EXPECT_NE(requestHash(first, service()), requestHash(linked(same, {getLink(LinkType::GameRound, "h")}), service()));
  EXPECT_NE(requestHash(p2pSpec(1, 2, 5), service()), requestHash(p2pSpec(1, 2, 6), service()));

  const JournalEntrySpec withInput = changed(p2pSpec(1, 2, 5),
                                             [](JournalEntryDraft::Fields& fields) noexcept
                                             {
                                               fields.planner_input = "x";
                                             });

  EXPECT_NE(requestHash(first, service()), requestHash(withInput, service()));
  EXPECT_NE(requestHash(first, service()), requestHash(first, strong<ServiceName>("account"))) << "the posting service is part of the request";
  // Links are hashed as a set: order doesn't matter.
  const JournalEntrySpec linksInOneOrder   = linked(p2pSpec(1, 2, 5), {getLink(LinkType::GameRound, "h"), getLink(LinkType::GameSession, "t")});
  const JournalEntrySpec linksInOtherOrder = linked(p2pSpec(1, 2, 5), {getLink(LinkType::GameSession, "t"), getLink(LinkType::GameRound, "h")});
  EXPECT_EQ(requestHash(linksInOneOrder, service()), requestHash(linksInOtherOrder, service()));
}

TEST(Chart, MigrationCatalogRowsMatchTheChartAndEnums)
{
  std::ifstream in(std::string(LEDGER_MIGRATIONS_DIR) + "/20261214220000_ledger.sql");
  ASSERT_TRUE(in) << "the ledger's migration is missing";
  std::stringstream file;
  file << in.rdbuf();
  const std::optional<std::string> expected = withCatalogRows(file.str(), *getStandardCatalog());
  ASSERT_TRUE(expected) << "the migration has no catalog-rows markers";
  EXPECT_EQ(file.str(), *expected) << "the migration's catalog rows are out of date: run ledger_seed_sql on it";
}

TEST(Chart, EveryAccountTypeHasNotes)
{
  const std::shared_ptr<Catalog> standardCatalog = getStandardCatalog();
  for (const auto& [id, definition] : standardCatalog->getAccountTypes())
  {
    EXPECT_FALSE(definition.notes().value().empty()) << definition.code().value();
  }
}

// The shard counts (chart::getShardCount): a hand's rake and its points share a shard, only a type that
// takes a ref is sharded, and the longest aggregator id with the largest clearing shard is still a ref.
TEST(Chart, ShardCountsFitTheirAccounts)
{
  EXPECT_EQ(getShardCount(AccountType::HouseRake), getShardCount(AccountType::HouseRakePointsIssuer));
  const std::shared_ptr<Catalog> standardCatalog = getStandardCatalog();
  for (const auto& [id, definition] : standardCatalog->getAccountTypes())
  {
    EXPECT_GE(getShardCount(id), 1u) << definition.code().value();
    EXPECT_TRUE(getShardCount(id) == 1 || definition.ref_type_id().has_value()) << definition.code().value() << " is sharded but takes no ref";
  }

  const std::string longestAggregator(61, 'a');
  EXPECT_TRUE(AggregatorId::create(longestAggregator).value.has_value());
  EXPECT_FALSE(AggregatorId::create(longestAggregator + "a").value.has_value()) << "AggregatorId grew: check the clearing ref still fits";
  const std::string longestRef = longestAggregator + ":" + std::to_string(getShardCount(AccountType::CasinoAggregatorClearing) - 1);
  EXPECT_TRUE(AccountRef::create(longestRef).value.has_value()) << longestRef.size() << " characters";
  for (const PspId provider : ledger_api::allValues<PspId>())
  {
    const std::string clearingRef = ledger_api::toStringStd(provider) + ":" + std::to_string(getShardCount(AccountType::PspClearing) - 1);
    EXPECT_TRUE(AccountRef::create(clearingRef).value.has_value()) << clearingRef;
  }
}

// Account::toJson() is in error words and planner inputs, and Account::digest() in idempotency keys
// (opening balance, restore): the same account always gives the same text and the same digest. The
// text is the nlohmann adapter's, the one the ledger builds with (keys in name order).
TEST(Types, ToJsonNeverChanges)
{
  EXPECT_EQ(kEur.toJson(), R"({"currency_id":978,"money_type_id":1})");
  EXPECT_EQ(availableAccount(5).toJson(), R"({"currency_id":978,"money_type_id":1,"owner_id":5,"ref":"","type_id":1})");
  EXPECT_EQ(operations::getPlayerInPlayAccount(strong<ledger_api::PlayerId>(5), kEur, strong<ledger_api::ExternalRefId>("t1")).toJson(),
            R"({"currency_id":978,"money_type_id":1,"owner_id":5,"ref":"t1","type_id":3})");
  EXPECT_EQ(availableAccount(5).digest(), availableAccount(5).digest());
  EXPECT_EQ(availableAccount(5).digest().size(), 16u);
  EXPECT_NE(availableAccount(5).digest(), availableAccount(6).digest());
  EXPECT_EQ(ledger_api::toStringStd(PostingResult::IdempotencyConflict), "IdempotencyConflict");
}
