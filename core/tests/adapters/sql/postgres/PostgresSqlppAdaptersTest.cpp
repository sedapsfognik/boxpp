// PostgreSQL-specific behaviour of the sqlpp11 adapters (no database needed).
// The database-agnostic behaviour is covered by the typed tests in adapters/sql/
// (Sqlpp*BaseTest.cpp); the real-server round trip by PostgresSqlppIntegrationTest.cpp.

#include "adapters/sql/mock/MockColumn.hpp"
#include "adapters/sql/mock/ResultField.hpp"
#include "adapters/sql/mock/ResultRow.hpp"
#include "adapters/sql/mock/ResultSet.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/adapters/sql/PostgresSqlppResultReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowWriter.hpp>
#include <gtest/gtest.h>

using namespace boxpp;

namespace
{

BOXPP_MOCK_COLUMN(ColActive, "active");
BOXPP_MOCK_COLUMN(ColCount, "count");

using ActiveBoolField = mock_sqlpp::ResultField<ColActive, bool>;
using ActiveIntField  = mock_sqlpp::ResultField<ColActive, int64_t>;
// PostgreSQL integer columns are signed (sqlpp11 integral → int64_t).
using CountField = mock_sqlpp::ResultField<ColCount, int64_t>;

} // namespace

// =============================================================================
// MIME types
// =============================================================================

TEST(PostgresSqlppAdaptersTest, MimeTypes)
{
  auto row = mock_sqlpp::ResultRow(CountField{1, false});
  const PostgresSqlppRowReader rowReader(row);
  EXPECT_EQ(rowReader.getMimeType(), "application/x-postgres-row");

  const mock_sqlpp::ResultSet<decltype(row)> rs{};
  const PostgresSqlppResultReader resultReader(rs);
  EXPECT_EQ(resultReader.getMimeType(), "application/x-postgres-result");

  const PostgresSqlppRowWriter writer{};
  EXPECT_EQ(writer.getMimeType(), "application/x-postgres-row");
}

// =============================================================================
// Booleans: BOOLEAN is a real type, integers are not booleans
// =============================================================================

TEST(PostgresSqlppRowReaderTest, BooleanColumnReadsAsBool)
{
  const auto row = mock_sqlpp::ResultRow(ActiveBoolField{false, false});
  const PostgresSqlppRowReader reader(row);

  EXPECT_FALSE(reader.isBoolField("active").has_value());
  std::optional<bool> val;
  EXPECT_FALSE(reader.getBoolField("active", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_FALSE(*val);
}

TEST(PostgresSqlppRowReaderTest, IntegerOneIsNotABool)
{
  const auto row = mock_sqlpp::ResultRow(ActiveIntField{1, false});
  const PostgresSqlppRowReader reader(row);

  EXPECT_TRUE(reader.isBoolField("active").has_value());
  std::optional<bool> val;
  EXPECT_TRUE(reader.getBoolField("active", val).has_value());
}

// =============================================================================
// Unsigned model fields from signed columns
// =============================================================================

TEST(PostgresSqlppRowReaderTest, SignedColumnReadsIntoUnsignedField)
{
  const auto row = mock_sqlpp::ResultRow(CountField{42, false});
  const PostgresSqlppRowReader reader(row);

  std::optional<uint32_t> val;
  EXPECT_FALSE(reader.getUInt32Field("count", val).has_value());
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 42u);
}

TEST(PostgresSqlppRowReaderTest, NegativeValueIntoUnsignedFieldIsAnError)
{
  const auto row = mock_sqlpp::ResultRow(CountField{-1, false});
  const PostgresSqlppRowReader reader(row);

  std::optional<uint64_t> val;
  EXPECT_TRUE(reader.getUInt64Field("count", val).has_value());
}

TEST(PostgresSqlppResultReaderTest, RowsUsePostgresBooleanRules)
{
  using Row = decltype(mock_sqlpp::ResultRow(ActiveIntField{}));
  mock_sqlpp::ResultSet<Row> rs;
  rs.rows.push_back(mock_sqlpp::ResultRow(ActiveIntField{1, false}));

  const PostgresSqlppResultReader reader(rs);
  const std::unique_ptr<boxpp::IDataReader> elem = reader.getArrayFieldElement("items", 0);
  ASSERT_NE(elem, nullptr);

  std::optional<bool> val;
  EXPECT_TRUE(elem->getBoolField("active", val).has_value());
}
