#pragma once

#include "SqlppItems.hpp"

#include <cstdint>
#include <limits>
#include <optional>
#include <string>

template<typename Db>
void SqlppIntegrationTest<Db>::SetUp()
{
  if (const auto reason = Db::skipReason())
  {
    GTEST_SKIP() << *reason;
  }

  testConnection<Db>() = Db::connect();
  ASSERT_NE(testConnection<Db>(), nullptr);
  Db::recreateTable(*testConnection<Db>());
}

template<typename Db>
void SqlppIntegrationTest<Db>::TearDown()
{
  testConnection<Db>().reset();
}

TYPED_TEST_SUITE_P(SqlppIntegrationTest);

TYPED_TEST_P(SqlppIntegrationTest, InsertReturnsGeneratedIds)
{
  const auto first  = insertDraft<TypeParam>("first", 1, 1.5, true, std::nullopt);
  const auto second = insertDraft<TypeParam>("second", 2, 2.5, false, std::nullopt);

  ASSERT_TRUE(first.has_value());
  ASSERT_TRUE(second.has_value());
  EXPECT_GT(*first, 0);
  EXPECT_EQ(*second, *first + 1);
}

TYPED_TEST_P(SqlppIntegrationTest, RowReaderReadsInsertedRow)
{
  const auto id = insertDraft<TypeParam>("widget", 42, 9.75, true, std::string("fragile"));
  ASSERT_TRUE(id.has_value());

  const auto item = readItem<TypeParam>(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_EQ(static_cast<int64_t>(item->id()), *id);
  EXPECT_EQ(item->title(), "widget");
  EXPECT_EQ(item->quantity(), 42);
  EXPECT_DOUBLE_EQ(item->price(), 9.75);
  EXPECT_TRUE(item->active());
  ASSERT_TRUE(item->notes().has_value());
  EXPECT_EQ(*item->notes(), "fragile");
  // timestamp: written and read back as milliseconds since the epoch
  EXPECT_EQ(item->created_at(), itemsCreatedAt);
}

TYPED_TEST_P(SqlppIntegrationTest, FalseFlagRoundTrips)
{
  const auto id = insertDraft<TypeParam>("off", 0, 0.0, false, std::nullopt);
  ASSERT_TRUE(id.has_value());

  const auto item = readItem<TypeParam>(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_FALSE(item->active());
}

TYPED_TEST_P(SqlppIntegrationTest, NullColumnReadsAsAbsentOptional)
{
  const auto id = insertDraft<TypeParam>("no notes", 1, 1.0, true, std::nullopt);
  ASSERT_TRUE(id.has_value());

  const auto item = readItem<TypeParam>(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_FALSE(item->notes().has_value());
}

TYPED_TEST_P(SqlppIntegrationTest, ExtremeValuesRoundTrip)
{
  const auto low  = insertDraft<TypeParam>("low", std::numeric_limits<int32_t>::min(), -1.0e300, false, std::nullopt);
  const auto high = insertDraft<TypeParam>("high", std::numeric_limits<int32_t>::max(), 1.0e300, true, std::nullopt);
  ASSERT_TRUE(low.has_value());
  ASSERT_TRUE(high.has_value());

  const auto lowItem  = readItem<TypeParam>(*low);
  const auto highItem = readItem<TypeParam>(*high);
  ASSERT_NE(lowItem, nullptr);
  ASSERT_NE(highItem, nullptr);
  EXPECT_EQ(lowItem->quantity(), std::numeric_limits<int32_t>::min());
  EXPECT_EQ(highItem->quantity(), std::numeric_limits<int32_t>::max());
  EXPECT_DOUBLE_EQ(lowItem->price(), -1.0e300);
  EXPECT_DOUBLE_EQ(highItem->price(), 1.0e300);
}

TYPED_TEST_P(SqlppIntegrationTest, StringsAreEscaped)
{
  const std::string title = "O'Reilly \"quoted\" back\\slash; DROP TABLE boxpp_it_items; -- ünïcødé";
  const auto id           = insertDraft<TypeParam>(title, 1, 1.0, true, std::string("it's"));
  ASSERT_TRUE(id.has_value());

  const auto item = readItem<TypeParam>(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_EQ(item->title(), title);
  EXPECT_EQ(item->notes().value_or(""), "it's");
}

TYPED_TEST_P(SqlppIntegrationTest, ResultReaderReadsAllRows)
{
  const auto a = insertDraft<TypeParam>("a", 1, 1.0, true, std::nullopt);
  const auto b = insertDraft<TypeParam>("b", 2, 2.0, false, std::string("bee"));
  ASSERT_TRUE(a.has_value());
  ASSERT_TRUE(b.has_value());

  const auto list = readAll<TypeParam>();
  ASSERT_NE(list, nullptr);
  ASSERT_EQ(list->items().size(), 2u);
  const auto* const first  = boxpp::elementAt(list->items(), 0);
  const auto* const second = boxpp::elementAt(list->items(), 1);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  EXPECT_EQ(static_cast<int64_t>(first->id()), *a);
  EXPECT_EQ(first->title(), "a");
  EXPECT_TRUE(first->active());
  EXPECT_FALSE(first->notes().has_value());
  EXPECT_EQ(static_cast<int64_t>(second->id()), *b);
  EXPECT_EQ(second->title(), "b");
  EXPECT_EQ(second->quantity(), 2);
  EXPECT_FALSE(second->active());
  EXPECT_EQ(second->notes().value_or(""), "bee");
}

TYPED_TEST_P(SqlppIntegrationTest, EmptyResultReadsAsEmptyList)
{
  const auto list = readAll<TypeParam>();
  ASSERT_NE(list, nullptr);
  EXPECT_TRUE(list->items().empty());
}

TYPED_TEST_P(SqlppIntegrationTest, UpdateRewritesRow)
{
  const auto id    = insertDraft<TypeParam>("before", 1, 1.0, false, std::string("old"));
  const auto other = insertDraft<TypeParam>("untouched", 7, 7.0, false, std::nullopt);
  ASSERT_TRUE(id.has_value());
  ASSERT_TRUE(other.has_value());

  const auto later              = itemsCreatedAt + std::chrono::hours(25) + std::chrono::milliseconds(7);
  const auto [draft, createErr] = SqlItemDraftValidator::create("after", 5, 5.5, true, std::string("new"), later);
  ASSERT_FALSE(createErr.has_value()) << *createErr;

  typename TypeParam::RowWriter writer(connection<TypeParam>(), typename TypeParam::Items{}, static_cast<uint64_t>(*id));
  const auto result = SqlItemDraftValidator::write(*draft, writer);
  ASSERT_FALSE(result.error.has_value()) << *result.error;
  EXPECT_EQ(result.id, id);

  const auto item = readItem<TypeParam>(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_EQ(item->title(), "after");
  EXPECT_EQ(item->quantity(), 5);
  EXPECT_DOUBLE_EQ(item->price(), 5.5);
  EXPECT_TRUE(item->active());
  EXPECT_EQ(item->notes().value_or(""), "new");
  EXPECT_EQ(item->created_at(), later);

  const auto untouched = readItem<TypeParam>(*other);
  ASSERT_NE(untouched, nullptr);
  EXPECT_EQ(untouched->title(), "untouched");
}

TYPED_TEST_P(SqlppIntegrationTest, ExplicitIdIsWrittenAndReturned)
{
  const auto [item, createErr] = SqlItemValidator::create(uint64_t{1000}, "explicit", 3, 3.0, true, std::nullopt, itemsCreatedAt);
  ASSERT_FALSE(createErr.has_value()) << *createErr;

  typename TypeParam::RowWriter writer(connection<TypeParam>(), typename TypeParam::ItemsExplicitId{});
  const auto result = SqlItemValidator::write(*item, writer);
  ASSERT_FALSE(result.error.has_value()) << *result.error;
  EXPECT_EQ(result.id, std::optional<int64_t>{1000});

  const auto stored = readItem<TypeParam>(1000);
  ASSERT_NE(stored, nullptr);
  EXPECT_EQ(stored->title(), "explicit");
}

TYPED_TEST_P(SqlppIntegrationTest, MissingRowReadsAsNothing)
{
  EXPECT_EQ(readItem<TypeParam>(12345), nullptr);
}

REGISTER_TYPED_TEST_SUITE_P(SqlppIntegrationTest,
                            InsertReturnsGeneratedIds,
                            RowReaderReadsInsertedRow,
                            FalseFlagRoundTrips,
                            NullColumnReadsAsAbsentOptional,
                            ExtremeValuesRoundTrip,
                            StringsAreEscaped,
                            ResultReaderReadsAllRows,
                            EmptyResultReadsAsEmptyList,
                            UpdateRewritesRow,
                            ExplicitIdIsWrittenAndReturned,
                            MissingRowReadsAsNothing);
