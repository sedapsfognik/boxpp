#pragma once

#include "models/SqlItemDraftValidator.hpp"
#include "models/SqlItemListValidator.hpp"
#include "models/SqlItemValidator.hpp"

#include <limits>

#include <boxpp/CheckedAccess.hpp>
#include <sqlpp11/sqlpp11.h>

template<typename Db>
void SqlppIntegrationTest<Db>::SetUp()
{
  if (const auto reason = Db::skipReason())
  {
    GTEST_SKIP() << *reason;
  }
  conn_ = Db::connect();
  ASSERT_NE(conn_, nullptr);
  Db::recreateTable(*conn_);
}

template<typename Db>
typename SqlppIntegrationTest<Db>::Connection& SqlppIntegrationTest<Db>::conn()
{
  return *conn_;
}

template<typename Db>
std::chrono::system_clock::time_point SqlppIntegrationTest<Db>::createdAt()
{
  return std::chrono::system_clock::time_point(std::chrono::milliseconds(1700000000123));
}

template<typename Db>
std::optional<int64_t>
SqlppIntegrationTest<Db>::insertDraft(const std::string& title, int32_t quantity, double price, bool active, const std::optional<std::string>& notes)
{
  const auto [draft, createErr] = SqlItemDraftValidator::create(title, quantity, price, active, notes, createdAt());
  EXPECT_FALSE(createErr.has_value()) << createErr.value_or("");
  if (!draft)
  {
    return std::nullopt;
  }

  RowWriter writer(conn(), Items{});
  writer.skip({"id"});
  const auto result = SqlItemDraftValidator::write(*draft, writer);
  EXPECT_FALSE(result.error.has_value()) << result.error.value_or("");
  return result.id;
}

template<typename Db>
std::shared_ptr<SqlItem> SqlppIntegrationTest<Db>::readItem(int64_t id)
{
  const Items t{};
  auto rows = conn()(sqlpp::select(sqlpp::all_of(t)).from(t).where(t.id == static_cast<uint64_t>(id)));
  // A sqlpp11 result is a single-pass range: the first row, if there is one.
  for (const auto& row : rows)
  {
    RowReader reader(row);
    const auto [item, error] = SqlItemValidator::create(reader);
    EXPECT_FALSE(error.has_value()) << error.value_or("");
    return item;
  }
  return nullptr;
}

template<typename Db>
std::shared_ptr<SqlItemList> SqlppIntegrationTest<Db>::readAll()
{
  const Items t{};
  ResultReader reader(conn()(sqlpp::select(sqlpp::all_of(t)).from(t).unconditionally().order_by(t.id.asc())));
  const auto [list, error] = SqlItemListValidator::create(reader);
  EXPECT_FALSE(error.has_value()) << error.value_or("");
  return list;
}

TYPED_TEST_SUITE_P(SqlppIntegrationTest);

TYPED_TEST_P(SqlppIntegrationTest, InsertReturnsGeneratedIds)
{
  const auto first  = this->insertDraft("first", 1, 1.5, true, std::nullopt);
  const auto second = this->insertDraft("second", 2, 2.5, false, std::nullopt);

  ASSERT_TRUE(first.has_value());
  ASSERT_TRUE(second.has_value());
  EXPECT_GT(*first, 0);
  EXPECT_EQ(*second, *first + 1);
}

TYPED_TEST_P(SqlppIntegrationTest, RowReaderReadsInsertedRow)
{
  const auto id = this->insertDraft("widget", 42, 9.75, true, std::string("fragile"));
  ASSERT_TRUE(id.has_value());

  const auto item = this->readItem(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_EQ(static_cast<int64_t>(item->id()), *id);
  EXPECT_EQ(item->title(), "widget");
  EXPECT_EQ(item->quantity(), 42);
  EXPECT_DOUBLE_EQ(item->price(), 9.75);
  EXPECT_TRUE(item->active());
  ASSERT_TRUE(item->notes().has_value());
  EXPECT_EQ(*item->notes(), "fragile");
  // timestamp: written and read back as milliseconds since the epoch
  EXPECT_EQ(item->created_at(), TestFixture::createdAt());
}

TYPED_TEST_P(SqlppIntegrationTest, FalseFlagRoundTrips)
{
  const auto id = this->insertDraft("off", 0, 0.0, false, std::nullopt);
  ASSERT_TRUE(id.has_value());

  const auto item = this->readItem(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_FALSE(item->active());
}

TYPED_TEST_P(SqlppIntegrationTest, NullColumnReadsAsAbsentOptional)
{
  const auto id = this->insertDraft("no notes", 1, 1.0, true, std::nullopt);
  ASSERT_TRUE(id.has_value());

  const auto item = this->readItem(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_FALSE(item->notes().has_value());
}

TYPED_TEST_P(SqlppIntegrationTest, ExtremeValuesRoundTrip)
{
  const auto low  = this->insertDraft("low", std::numeric_limits<int32_t>::min(), -1.0e300, false, std::nullopt);
  const auto high = this->insertDraft("high", std::numeric_limits<int32_t>::max(), 1.0e300, true, std::nullopt);
  ASSERT_TRUE(low.has_value());
  ASSERT_TRUE(high.has_value());

  const auto lowItem  = this->readItem(*low);
  const auto highItem = this->readItem(*high);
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
  const auto id           = this->insertDraft(title, 1, 1.0, true, std::string("it's"));
  ASSERT_TRUE(id.has_value());

  const auto item = this->readItem(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_EQ(item->title(), title);
  EXPECT_EQ(item->notes().value_or(""), "it's");
}

TYPED_TEST_P(SqlppIntegrationTest, ResultReaderReadsAllRows)
{
  const auto a = this->insertDraft("a", 1, 1.0, true, std::nullopt);
  const auto b = this->insertDraft("b", 2, 2.0, false, std::string("bee"));
  ASSERT_TRUE(a.has_value());
  ASSERT_TRUE(b.has_value());

  const auto list = this->readAll();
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
  const auto list = this->readAll();
  ASSERT_NE(list, nullptr);
  EXPECT_TRUE(list->items().empty());
}

TYPED_TEST_P(SqlppIntegrationTest, UpdateRewritesRow)
{
  const auto id    = this->insertDraft("before", 1, 1.0, false, std::string("old"));
  const auto other = this->insertDraft("untouched", 7, 7.0, false, std::nullopt);
  ASSERT_TRUE(id.has_value());
  ASSERT_TRUE(other.has_value());

  const auto later              = TestFixture::createdAt() + std::chrono::hours(25) + std::chrono::milliseconds(7);
  const auto [draft, createErr] = SqlItemDraftValidator::create("after", 5, 5.5, true, std::string("new"), later);
  ASSERT_FALSE(createErr.has_value()) << *createErr;

  typename TestFixture::RowWriter writer(this->conn(), typename TestFixture::Items{}, static_cast<uint64_t>(*id));
  const auto result = SqlItemDraftValidator::write(*draft, writer);
  ASSERT_FALSE(result.error.has_value()) << *result.error;
  EXPECT_EQ(result.id, id);

  const auto item = this->readItem(*id);
  ASSERT_NE(item, nullptr);
  EXPECT_EQ(item->title(), "after");
  EXPECT_EQ(item->quantity(), 5);
  EXPECT_DOUBLE_EQ(item->price(), 5.5);
  EXPECT_TRUE(item->active());
  EXPECT_EQ(item->notes().value_or(""), "new");
  EXPECT_EQ(item->created_at(), later);

  const auto untouched = this->readItem(*other);
  ASSERT_NE(untouched, nullptr);
  EXPECT_EQ(untouched->title(), "untouched");
}

TYPED_TEST_P(SqlppIntegrationTest, ExplicitIdIsWrittenAndReturned)
{
  const auto [item, createErr] = SqlItemValidator::create(uint64_t{1000}, "explicit", 3, 3.0, true, std::nullopt, TestFixture::createdAt());
  ASSERT_FALSE(createErr.has_value()) << *createErr;

  typename TestFixture::RowWriter writer(this->conn(), typename TestFixture::ItemsExplicitId{});
  const auto result = SqlItemValidator::write(*item, writer);
  ASSERT_FALSE(result.error.has_value()) << *result.error;
  EXPECT_EQ(result.id, std::optional<int64_t>{1000});

  const auto stored = this->readItem(1000);
  ASSERT_NE(stored, nullptr);
  EXPECT_EQ(stored->title(), "explicit");
}

TYPED_TEST_P(SqlppIntegrationTest, MissingRowReadsAsNothing)
{
  EXPECT_EQ(this->readItem(12345), nullptr);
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
