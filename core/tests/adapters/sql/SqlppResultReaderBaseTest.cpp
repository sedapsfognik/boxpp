#include "adapters/sql/mock/MockColumn.hpp"
#include "adapters/sql/mock/ResultField.hpp"
#include "adapters/sql/mock/ResultRow.hpp"
#include "adapters/sql/mock/ResultSet.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include <boxpp/adapters/sql/MysqlSqlppResultReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppResultReader.hpp>
#include <gtest/gtest.h>

using namespace boxpp;

// Database-agnostic behaviour of the sqlpp11 result-set readers, run against
// both MysqlSqlppResultReader and PostgresSqlppResultReader.
template<typename Reader>
class SqlppResultReaderBaseTest : public ::testing::Test
{
};

// Both databases' SqlppResultReader: the MySQL and the PostgreSQL one.
using ResultReaderTypes = ::testing::Types<boxpp::MysqlSqlppResultReader, boxpp::PostgresSqlppResultReader>;

TYPED_TEST_SUITE(SqlppResultReaderBaseTest, ResultReaderTypes);

// =============================================================================
// Column alias tags
// =============================================================================

BOXPP_MOCK_COLUMN(ColId, "id");
BOXPP_MOCK_COLUMN(ColName, "name");
BOXPP_MOCK_COLUMN(ColScore, "score");

using IdField    = mock_sqlpp::ResultField<ColId, uint64_t>;
using NameField  = mock_sqlpp::ResultField<ColName, std::string>;
using ScoreField = mock_sqlpp::ResultField<ColScore, double>;

using TestRow       = mock_sqlpp::ResultRow<IdField, NameField, ScoreField>;
using TestResultSet = mock_sqlpp::ResultSet<TestRow>;

// =============================================================================
// Helpers
// =============================================================================

namespace
{

TestRow makeTestRow(const uint64_t id, const std::string& name, const double score)
{
  return TestRow(IdField{id, false}, NameField{name, false}, ScoreField{score, false});
}

// `element` as the row reader `resultReader` hands out (RowReader, deduced from the result
// reader's base), or nullptr when it is another reader.
template<typename RowReader>
const RowReader* asRowReaderOf(const boxpp::detail::SqlppResultReaderBase<RowReader>& /*resultReader*/, const boxpp::DataReader* element)
{
  return dynamic_cast<const RowReader*>(element);
}

} // namespace

// =============================================================================
// Tests
// =============================================================================

TYPED_TEST(SqlppResultReaderBaseTest, EmptyResultSet)
{
  const TestResultSet rs{};
  const TypeParam reader(rs);

  EXPECT_EQ(reader.size(), 0u);
}

TYPED_TEST(SqlppResultReaderBaseTest, HasFieldItems)
{
  const TestResultSet rs{};
  const TypeParam reader(rs);

  EXPECT_FALSE(reader.hasField("items").has_value());
}

TYPED_TEST(SqlppResultReaderBaseTest, HasFieldAnyName)
{
  const TestResultSet rs{};
  const TypeParam reader(rs);

  EXPECT_FALSE(reader.hasField("foo").has_value());
  EXPECT_FALSE(reader.hasField("configs").has_value());
  EXPECT_FALSE(reader.hasField("anything").has_value());
}

TYPED_TEST(SqlppResultReaderBaseTest, IsNullFieldItems)
{
  const TestResultSet rs{};
  const TypeParam reader(rs);

  // "items" exists and is not null
  const std::optional<std::string> error = reader.isNullField("items");
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("not null"), std::string::npos);
}

TYPED_TEST(SqlppResultReaderBaseTest, IsArrayFieldItems)
{
  TestResultSet rs;
  rs.rows.push_back(makeTestRow(1, "Alice", 95.0));

  const TypeParam reader(rs);

  EXPECT_FALSE(reader.isArrayField("items").has_value());
}

TYPED_TEST(SqlppResultReaderBaseTest, IsArrayFieldAnyName)
{
  const TestResultSet rs{};
  const TypeParam reader(rs);

  EXPECT_FALSE(reader.isArrayField("other").has_value());
  EXPECT_FALSE(reader.isArrayField("configs").has_value());
}

TYPED_TEST(SqlppResultReaderBaseTest, GetArrayFieldSizeEmpty)
{
  const TestResultSet rs{};
  const TypeParam reader(rs);

  std::uint64_t size                     = 999;
  const std::optional<std::string> error = reader.getArrayFieldSize("items", size);
  EXPECT_FALSE(error.has_value());
  EXPECT_EQ(size, 0u);
}

TYPED_TEST(SqlppResultReaderBaseTest, GetArrayFieldSizeMultipleRows)
{
  TestResultSet rs;
  rs.rows.push_back(makeTestRow(1, "Alice", 90.0));
  rs.rows.push_back(makeTestRow(2, "Bob", 85.0));
  rs.rows.push_back(makeTestRow(3, "Charlie", 77.5));

  const TypeParam reader(rs);

  EXPECT_EQ(reader.size(), 3u);

  std::uint64_t size                     = 0;
  const std::optional<std::string> error = reader.getArrayFieldSize("items", size);
  EXPECT_FALSE(error.has_value());
  EXPECT_EQ(size, 3u);
}

TYPED_TEST(SqlppResultReaderBaseTest, GetArrayFieldSizeAnyName)
{
  TestResultSet rs;
  rs.rows.push_back(makeTestRow(1, "Alice", 90.0));

  const TypeParam reader(rs);

  std::uint64_t size                     = 0;
  const std::optional<std::string> error = reader.getArrayFieldSize("rows", size);
  EXPECT_FALSE(error.has_value());
  EXPECT_EQ(size, 1u);
}

TYPED_TEST(SqlppResultReaderBaseTest, GetArrayFieldElement)
{
  TestResultSet rs;
  rs.rows.push_back(makeTestRow(10, "Alice", 95.5));
  rs.rows.push_back(makeTestRow(20, "Bob", 88.0));

  const TypeParam reader(rs);

  // Element 0
  const std::unique_ptr<boxpp::DataReader> elem0 = reader.getArrayFieldElement("items", 0);
  ASSERT_NE(elem0, nullptr);
  // Each row is handed out as this database's row reader.
  EXPECT_NE(asRowReaderOf(reader, elem0.get()), nullptr);

  std::optional<uint64_t> id;
  EXPECT_FALSE(elem0->getUInt64Field("id", id).has_value());
  EXPECT_EQ(id, 10u);

  std::optional<std::string> name;
  EXPECT_FALSE(elem0->getStringField("name", name).has_value());
  EXPECT_EQ(name, "Alice");

  std::optional<double> score;
  EXPECT_FALSE(elem0->getF64Field("score", score).has_value());
  EXPECT_DOUBLE_EQ(*score, 95.5);

  // Element 1
  const std::unique_ptr<boxpp::DataReader> elem1 = reader.getArrayFieldElement("items", 1);
  ASSERT_NE(elem1, nullptr);

  EXPECT_FALSE(elem1->getUInt64Field("id", id).has_value());
  EXPECT_EQ(id, 20u);

  EXPECT_FALSE(elem1->getStringField("name", name).has_value());
  EXPECT_EQ(name, "Bob");
}

TYPED_TEST(SqlppResultReaderBaseTest, GetArrayFieldElementOutOfBounds)
{
  TestResultSet rs;
  rs.rows.push_back(makeTestRow(1, "Alice", 90.0));

  const TypeParam reader(rs);

  const std::unique_ptr<boxpp::DataReader> elem = reader.getArrayFieldElement("items", 1);
  EXPECT_EQ(elem, nullptr);
}

TYPED_TEST(SqlppResultReaderBaseTest, GetArrayFieldElementAnyName)
{
  TestResultSet rs;
  rs.rows.push_back(makeTestRow(1, "Alice", 90.0));

  const TypeParam reader(rs);

  const std::unique_ptr<boxpp::DataReader> elem = reader.getArrayFieldElement("configs", 0);
  ASSERT_NE(elem, nullptr);

  std::optional<uint64_t> id;
  elem->getUInt64Field("id", id);
  EXPECT_EQ(id, 1u);
}

TYPED_TEST(SqlppResultReaderBaseTest, ScalarGettersReturnError)
{
  TestResultSet rs;
  rs.rows.push_back(makeTestRow(1, "Alice", 90.0));

  const TypeParam reader(rs);

  std::optional<int32_t> i32;
  EXPECT_TRUE(reader.getInt32Field("id", i32).has_value());
  EXPECT_FALSE(i32.has_value());

  std::optional<std::string> str;
  EXPECT_TRUE(reader.getStringField("name", str).has_value());
  EXPECT_FALSE(str.has_value());

  std::optional<bool> b;
  EXPECT_TRUE(reader.getBoolField("active", b).has_value());
  EXPECT_FALSE(b.has_value());
}

TYPED_TEST(SqlppResultReaderBaseTest, NestedObjectNotSupported)
{
  const TestResultSet rs{};
  const TypeParam reader(rs);

  EXPECT_TRUE(reader.isNestedObjectField("foo").has_value());
  EXPECT_EQ(reader.getNestedObjectField("foo"), nullptr);
}

TYPED_TEST(SqlppResultReaderBaseTest, ConstructFromRvalue)
{
  // Verify the reader can be constructed from a temporary (rvalue) result set
  const auto makeResultSet = []()
  {
    TestResultSet rs;
    rs.rows.push_back(makeTestRow(42, "Temp", 100.0));
    return rs;
  };

  const TypeParam reader(makeResultSet());
  EXPECT_EQ(reader.size(), 1u);

  const std::unique_ptr<boxpp::DataReader> elem = reader.getArrayFieldElement("items", 0);
  ASSERT_NE(elem, nullptr);

  std::optional<uint64_t> id;
  elem->getUInt64Field("id", id);
  EXPECT_EQ(id, 42u);
}

TYPED_TEST(SqlppResultReaderBaseTest, CopySemantics)
{
  TestResultSet rs;
  rs.rows.push_back(makeTestRow(1, "Alice", 90.0));
  rs.rows.push_back(makeTestRow(2, "Bob", 80.0));

  const TypeParam reader(rs);
  const TypeParam copy = reader; // NOLINT(performance-unnecessary-copy-initialization)

  EXPECT_EQ(copy.size(), 2u);

  std::uint64_t size = 0;
  copy.getArrayFieldSize("items", size);
  EXPECT_EQ(size, 2u);
}

TYPED_TEST(SqlppResultReaderBaseTest, MoveSemantics)
{
  TestResultSet rs;
  rs.rows.push_back(makeTestRow(1, "Alice", 90.0));

  TypeParam reader(rs);
  const TypeParam moved(std::move(reader));

  EXPECT_EQ(moved.size(), 1u);

  const std::unique_ptr<boxpp::DataReader> elem = moved.getArrayFieldElement("items", 0);
  ASSERT_NE(elem, nullptr);

  std::optional<std::string> name;
  elem->getStringField("name", name);
  EXPECT_EQ(name, "Alice");
}

TYPED_TEST(SqlppResultReaderBaseTest, NullFieldsInRows)
{
  // A row where some fields are NULL
  const IdField idF{5, false};
  const NameField nameF{{}, true};   // NULL
  const ScoreField scoreF{{}, true}; // NULL

  TestResultSet rs;
  rs.rows.push_back(mock_sqlpp::ResultRow(idF, nameF, scoreF));

  const TypeParam reader(rs);

  const std::unique_ptr<boxpp::DataReader> elem = reader.getArrayFieldElement("items", 0);
  ASSERT_NE(elem, nullptr);

  std::optional<uint64_t> id;
  elem->getUInt64Field("id", id);
  EXPECT_EQ(id, 5u);

  // NULL fields are absent in SqlppRowReader
  std::optional<std::string> name;
  elem->getStringField("name", name);
  EXPECT_FALSE(name.has_value());

  std::optional<double> score;
  elem->getF64Field("score", score);
  EXPECT_FALSE(score.has_value());
}
