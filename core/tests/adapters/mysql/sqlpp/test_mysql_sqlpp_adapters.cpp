// MySQL-specific behaviour of the sqlpp11 adapters (no database needed).
// The database-agnostic behaviour is covered by the typed tests in
// adapters/detail/; the real-server round trip by test_mysql_sqlpp_integration.cpp.

#include "adapters/detail/sqlpp_test_support.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <gtest/gtest.h>

using namespace boxpp;

namespace
{

struct ColActive
{
  static constexpr const char _literal[] = "active";
};

struct ColName
{
  static constexpr const char _literal[] = "name";
};

// sqlpp11-ddl2cpp generates TINYINT(1) (MySQL's BOOL) as an integer column.
using ActiveTinyIntField  = mock_sqlpp::ResultField<ColActive, int64_t>;
using ActiveUTinyIntField = mock_sqlpp::ResultField<ColActive, uint64_t>;
using ActiveBoolField     = mock_sqlpp::ResultField<ColActive, bool>;
using NameField           = mock_sqlpp::ResultField<ColName, std::string>;

} // namespace

// =============================================================================
// MIME types
// =============================================================================

TEST(MysqlSqlppAdaptersTest, MimeTypes)
{
  auto row = mock_sqlpp::makeRow(NameField{"x", false});
  const MysqlSqlppRowReader rowReader(row);
  EXPECT_EQ(rowReader.getMimeType(), "application/x-mysql-row");

  const mock_sqlpp::ResultSet<decltype(row)> rs{};
  const MysqlSqlppResultReader resultReader(rs);
  EXPECT_EQ(resultReader.getMimeType(), "application/x-mysql-result");

  const MysqlSqlppRowWriter writer{};
  EXPECT_EQ(writer.getMimeType(), "application/x-mysql-row");
}

// =============================================================================
// Booleans: BOOL/BOOLEAN is TINYINT(1) in MySQL
// =============================================================================

TEST(MysqlSqlppRowReaderTest, TinyIntOneReadsAsTrue)
{
  const auto row = mock_sqlpp::makeRow(ActiveTinyIntField{1, false});
  const MysqlSqlppRowReader reader(row);

  EXPECT_FALSE(reader.isBoolField("active").has_value());
  std::optional<bool> val;
  EXPECT_FALSE(reader.getBoolField("active", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_TRUE(*val);
}

TEST(MysqlSqlppRowReaderTest, TinyIntZeroReadsAsFalse)
{
  const auto row = mock_sqlpp::makeRow(ActiveTinyIntField{0, false});
  const MysqlSqlppRowReader reader(row);

  std::optional<bool> val;
  EXPECT_FALSE(reader.getBoolField("active", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_FALSE(*val);
}

TEST(MysqlSqlppRowReaderTest, UnsignedTinyIntReadsAsBool)
{
  const auto row = mock_sqlpp::makeRow(ActiveUTinyIntField{1, false});
  const MysqlSqlppRowReader reader(row);

  std::optional<bool> val;
  EXPECT_FALSE(reader.getBoolField("active", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_TRUE(*val);
}

TEST(MysqlSqlppRowReaderTest, TinyIntOtherThanZeroOrOneIsNotABool)
{
  const auto row = mock_sqlpp::makeRow(ActiveTinyIntField{2, false});
  const MysqlSqlppRowReader reader(row);

  EXPECT_TRUE(reader.isBoolField("active").has_value());
  std::optional<bool> val;
  EXPECT_TRUE(reader.getBoolField("active", val).has_value());
}

TEST(MysqlSqlppRowReaderTest, NegativeTinyIntIsNotABool)
{
  const auto row = mock_sqlpp::makeRow(ActiveTinyIntField{-1, false});
  const MysqlSqlppRowReader reader(row);

  std::optional<bool> val;
  EXPECT_TRUE(reader.getBoolField("active", val).has_value());
}

TEST(MysqlSqlppRowReaderTest, BoolColumnReadsAsBool)
{
  const auto row = mock_sqlpp::makeRow(ActiveBoolField{true, false});
  const MysqlSqlppRowReader reader(row);

  std::optional<bool> val;
  EXPECT_FALSE(reader.getBoolField("active", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_TRUE(*val);
}

TEST(MysqlSqlppRowReaderTest, StringIsNotABool)
{
  const auto row = mock_sqlpp::makeRow(NameField{"1", false});
  const MysqlSqlppRowReader reader(row);

  EXPECT_TRUE(reader.isBoolField("name").has_value());
  std::optional<bool> val;
  EXPECT_TRUE(reader.getBoolField("name", val).has_value());
}

TEST(MysqlSqlppRowReaderTest, NullTinyIntIsAbsentBool)
{
  const auto row = mock_sqlpp::makeRow(ActiveTinyIntField{0, true});
  const MysqlSqlppRowReader reader(row);

  EXPECT_TRUE(reader.isBoolField("active").has_value()); // not found
  std::optional<bool> val = true;
  EXPECT_FALSE(reader.getBoolField("active", val).has_value());
  EXPECT_FALSE(val.has_value());
}

TEST(MysqlSqlppRowReaderTest, TinyIntStillReadsAsInteger)
{
  const auto row = mock_sqlpp::makeRow(ActiveTinyIntField{1, false});
  const MysqlSqlppRowReader reader(row);

  std::optional<int8_t> val;
  EXPECT_FALSE(reader.getInt8Field("active", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 1);
}

TEST(MysqlSqlppResultReaderTest, RowsUseMysqlBooleanRules)
{
  using Row = decltype(mock_sqlpp::makeRow(ActiveTinyIntField{}));
  mock_sqlpp::ResultSet<Row> rs;
  rs.rows.push_back(mock_sqlpp::makeRow(ActiveTinyIntField{1, false}));

  const MysqlSqlppResultReader reader(rs);
  const auto elem = reader.getArrayFieldElement("items", 0);
  ASSERT_NE(elem, nullptr);

  std::optional<bool> val;
  EXPECT_FALSE(elem->getBoolField("active", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_TRUE(*val);
}
