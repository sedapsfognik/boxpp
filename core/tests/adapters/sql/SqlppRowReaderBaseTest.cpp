#include "adapters/sql/mock/MockColumn.hpp"
#include "adapters/sql/mock/ResultField.hpp"
#include "adapters/sql/mock/ResultRow.hpp"
#include "models/AddressValidator.hpp"
#include "models/TestModelValidator.hpp"

#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <tuple>

#include <boxpp/adapters/sql/MysqlSqlppRowReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>
#include <gtest/gtest.h>

using namespace boxpp;

// Database-agnostic behaviour of the sqlpp11 row readers, run against both
// MysqlSqlppRowReader and PostgresSqlppRowReader. Database-specific behaviour
// (booleans, MIME types) is tested in adapters/mysql/ and adapters/postgres/.
template<typename Reader>
class SqlppRowReaderBaseTest : public ::testing::Test
{
};

// Both databases' SqlppRowReader: the MySQL and the PostgreSQL one.
using RowReaderTypes = ::testing::Types<boxpp::MysqlSqlppRowReader, boxpp::PostgresSqlppRowReader>;

TYPED_TEST_SUITE(SqlppRowReaderBaseTest, RowReaderTypes);

// =============================================================================
// Column alias tags — each provides _literal matching a SQL column name
// =============================================================================

BOXPP_MOCK_COLUMN(ColId, "id");
BOXPP_MOCK_COLUMN(ColTitle, "title");
BOXPP_MOCK_COLUMN(ColNotes, "notes");
BOXPP_MOCK_COLUMN(ColStreet, "street");
BOXPP_MOCK_COLUMN(ColCity, "city");
BOXPP_MOCK_COLUMN(ColZipcode, "zipcode");
BOXPP_MOCK_COLUMN(ColCount, "count");
BOXPP_MOCK_COLUMN(ColPrice, "price");
BOXPP_MOCK_COLUMN(ColRate, "rate");
BOXPP_MOCK_COLUMN(ColActive, "active");
BOXPP_MOCK_COLUMN(ColName, "name");
BOXPP_MOCK_COLUMN(ColCreatedAt, "created_at");
BOXPP_MOCK_COLUMN(ColVal, "val");

// Convenience aliases
using IdField      = mock_sqlpp::ResultField<ColId, int64_t>;
using TitleField   = mock_sqlpp::ResultField<ColTitle, std::string>;
using NotesField   = mock_sqlpp::ResultField<ColNotes, std::string>;
using StreetField  = mock_sqlpp::ResultField<ColStreet, std::string>;
using CityField    = mock_sqlpp::ResultField<ColCity, std::string>;
using ZipcodeField = mock_sqlpp::ResultField<ColZipcode, std::string>;
using CountField   = mock_sqlpp::ResultField<ColCount, int64_t>;
using PriceField   = mock_sqlpp::ResultField<ColPrice, double>;
using RateField    = mock_sqlpp::ResultField<ColRate, float>;
using ActiveField  = mock_sqlpp::ResultField<ColActive, bool>;
using NameField    = mock_sqlpp::ResultField<ColName, std::string>;
using UCountField  = mock_sqlpp::ResultField<ColCount, uint64_t>;
using ValI64Field  = mock_sqlpp::ResultField<ColVal, int64_t>;
using ValU64Field  = mock_sqlpp::ResultField<ColVal, uint64_t>;
using ValI32Field  = mock_sqlpp::ResultField<ColVal, int32_t>;
using ValDblField  = mock_sqlpp::ResultField<ColVal, double>;

using TimePoint      = std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds>;
using CreatedAtField = mock_sqlpp::ResultField<ColCreatedAt, TimePoint>;

// =============================================================================
// Basic scalar tests
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, StoresInt64Value)
{
  const auto row = mock_sqlpp::ResultRow(IdField{42, false});
  const TypeParam reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("id", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 42);
}

TYPED_TEST(SqlppRowReaderBaseTest, StoresUInt64Value)
{
  const auto row = mock_sqlpp::ResultRow(UCountField{999, false});
  const TypeParam reader(row);

  std::optional<uint64_t> val;
  EXPECT_FALSE(reader.getUInt64Field("count", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 999u);
}

TYPED_TEST(SqlppRowReaderBaseTest, StoresDoubleValue)
{
  const auto row = mock_sqlpp::ResultRow(PriceField{19.99, false});
  const TypeParam reader(row);

  std::optional<double> val;
  EXPECT_FALSE(reader.getF64Field("price", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_DOUBLE_EQ(*val, 19.99);
}

TYPED_TEST(SqlppRowReaderBaseTest, StoresStringValue)
{
  const auto row = mock_sqlpp::ResultRow(NameField{"Alice", false});
  const TypeParam reader(row);

  std::optional<std::string> val;
  EXPECT_FALSE(reader.getStringField("name", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "Alice");
}

TYPED_TEST(SqlppRowReaderBaseTest, StoresBoolValue)
{
  const auto row = mock_sqlpp::ResultRow(ActiveField{true, false});
  const TypeParam reader(row);

  std::optional<bool> val;
  EXPECT_FALSE(reader.getBoolField("active", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_TRUE(*val);
}

TYPED_TEST(SqlppRowReaderBaseTest, StoresFloatAsDouble)
{
  const auto row = mock_sqlpp::ResultRow(RateField{0.5f, false});
  const TypeParam reader(row);

  // float from sqlpp11 is stored; reading as f32 or f64 should work
  std::optional<float> val;
  EXPECT_FALSE(reader.getF32Field("rate", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_FLOAT_EQ(*val, 0.5f);
}

// =============================================================================
// Null handling — SQL NULL ≡ absent field
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, NullFieldIsAbsent)
{
  const auto row = mock_sqlpp::ResultRow(NotesField{"", true});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.hasField("notes")); // absent → error

  std::optional<std::string> val;
  EXPECT_FALSE(reader.getStringField("notes", val));
  EXPECT_FALSE(val.has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, NonNullFieldIsPresent)
{
  const auto row = mock_sqlpp::ResultRow(NotesField{"hello", false});
  const TypeParam reader(row);

  EXPECT_FALSE(reader.hasField("notes"));

  std::optional<std::string> val;
  EXPECT_FALSE(reader.getStringField("notes", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "hello");
}

TYPED_TEST(SqlppRowReaderBaseTest, NullIntFieldIsAbsent)
{
  const auto row = mock_sqlpp::ResultRow(CountField{0, true});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.hasField("count"));

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("count", val));
  EXPECT_FALSE(val.has_value());
}

// =============================================================================
// Missing field handling
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, MissingFieldReturnsNullopt)
{
  const auto row = mock_sqlpp::ResultRow(IdField{1, false});
  const TypeParam reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("nonexistent", val));
  EXPECT_FALSE(val.has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, HasFieldForExistingField)
{
  const auto row = mock_sqlpp::ResultRow(IdField{1, false});
  const TypeParam reader(row);

  EXPECT_FALSE(reader.hasField("id"));
}

TYPED_TEST(SqlppRowReaderBaseTest, HasFieldForMissingField)
{
  const auto row = mock_sqlpp::ResultRow(IdField{1, false});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.hasField("nope"));
}

// =============================================================================
// Numeric type widening / narrowing
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, WidenInt32ToInt64)
{
  const auto row = mock_sqlpp::ResultRow(ValI32Field{42, false});
  const TypeParam reader(row);

  std::optional<int64_t> result;
  EXPECT_FALSE(reader.getInt64Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 42);
}

TYPED_TEST(SqlppRowReaderBaseTest, NarrowInt64ToInt32InRange)
{
  const auto row = mock_sqlpp::ResultRow(ValI64Field{100, false});
  const TypeParam reader(row);

  std::optional<int32_t> result;
  EXPECT_FALSE(reader.getInt32Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 100);
}

TYPED_TEST(SqlppRowReaderBaseTest, NarrowInt64ToInt8OutOfRange)
{
  const auto row = mock_sqlpp::ResultRow(ValI64Field{200, false});
  const TypeParam reader(row);

  std::optional<int8_t> result;
  const std::optional<std::string> error = reader.getInt8Field("val", result);
  EXPECT_TRUE(error.has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, UnsignedToSignedConversionInRange)
{
  const auto row = mock_sqlpp::ResultRow(ValU64Field{100, false});
  const TypeParam reader(row);

  std::optional<int64_t> result;
  EXPECT_FALSE(reader.getInt64Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 100);
}

TYPED_TEST(SqlppRowReaderBaseTest, UnsignedToSignedOverflow)
{
  const auto row = mock_sqlpp::ResultRow(ValU64Field{static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1, false});
  const TypeParam reader(row);

  std::optional<int64_t> result;
  const std::optional<std::string> error = reader.getInt64Field("val", result);
  EXPECT_TRUE(error.has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, SignedNegativeToUnsignedFails)
{
  const auto row = mock_sqlpp::ResultRow(ValI64Field{-5, false});
  const TypeParam reader(row);

  std::optional<uint64_t> result;
  const std::optional<std::string> error = reader.getUInt64Field("val", result);
  EXPECT_TRUE(error.has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, DoubleToInt64ExactConversion)
{
  const auto row = mock_sqlpp::ResultRow(ValDblField{42.0, false});
  const TypeParam reader(row);

  std::optional<int64_t> result;
  EXPECT_FALSE(reader.getInt64Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 42);
}

TYPED_TEST(SqlppRowReaderBaseTest, DoubleToInt64FractionalFails)
{
  const auto row = mock_sqlpp::ResultRow(ValDblField{42.5, false});
  const TypeParam reader(row);

  std::optional<int64_t> result;
  const std::optional<std::string> error = reader.getInt64Field("val", result);
  EXPECT_TRUE(error.has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, Int64ToDoubleWidening)
{
  const auto row = mock_sqlpp::ResultRow(ValI64Field{42, false});
  const TypeParam reader(row);

  std::optional<double> result;
  EXPECT_FALSE(reader.getF64Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_DOUBLE_EQ(*result, 42.0);
}

// =============================================================================
// Type mismatch errors
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, StringFieldAsIntReturnsError)
{
  const auto row = mock_sqlpp::ResultRow(NameField{"hello", false});
  const TypeParam reader(row);

  std::optional<int64_t> val;
  const std::optional<std::string> error = reader.getInt64Field("name", val);
  EXPECT_TRUE(error.has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, IntFieldAsStringReturnsError)
{
  const auto row = mock_sqlpp::ResultRow(IdField{42, false});
  const TypeParam reader(row);

  std::optional<std::string> val;
  const std::optional<std::string> error = reader.getStringField("id", val);
  EXPECT_TRUE(error.has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, BoolFieldAsIntReturnsError)
{
  const auto row = mock_sqlpp::ResultRow(ActiveField{true, false});
  const TypeParam reader(row);

  std::optional<int64_t> val;
  const std::optional<std::string> error = reader.getInt64Field("active", val);
  EXPECT_TRUE(error.has_value());
}

// =============================================================================
// isStringField / isBoolField
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, IsStringFieldTrue)
{
  const auto row = mock_sqlpp::ResultRow(NameField{"test", false});
  const TypeParam reader(row);

  EXPECT_FALSE(reader.isStringField("name"));
}

TYPED_TEST(SqlppRowReaderBaseTest, IsStringFieldFalse)
{
  const auto row = mock_sqlpp::ResultRow(IdField{1, false});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.isStringField("id"));
}

TYPED_TEST(SqlppRowReaderBaseTest, IsBoolFieldTrue)
{
  const auto row = mock_sqlpp::ResultRow(ActiveField{true, false});
  const TypeParam reader(row);

  EXPECT_FALSE(reader.isBoolField("active"));
}

TYPED_TEST(SqlppRowReaderBaseTest, IsBoolFieldFalse)
{
  const auto row = mock_sqlpp::ResultRow(NameField{"test", false});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.isBoolField("name"));
}

// =============================================================================
// chrono time_point → int64_t milliseconds since the epoch (boxpp's `timestamp`)
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, TimePointStoredAsEpochMilliseconds)
{
  // sqlpp11 gives DATETIME/TIMESTAMP columns as microsecond time points;
  // boxpp's timestamp is milliseconds: 1700000000.123456 s → 1700000000123 ms.
  const auto tp  = TimePoint(std::chrono::microseconds(1700000000123456));
  const auto row = mock_sqlpp::ResultRow(CreatedAtField{tp, false});
  const TypeParam reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("created_at", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 1700000000123);
}

TYPED_TEST(SqlppRowReaderBaseTest, DatePointStoredAsEpochMilliseconds)
{
  using DayPoint = std::chrono::time_point<std::chrono::system_clock, std::chrono::duration<std::int32_t, std::ratio<86400>>>;
  const auto row = mock_sqlpp::ResultRow(mock_sqlpp::ResultField<ColCreatedAt, DayPoint>{DayPoint(DayPoint::duration(2)), false});
  const TypeParam reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("created_at", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 2 * 86400000LL);
}

TYPED_TEST(SqlppRowReaderBaseTest, PreEpochTimePointRoundsDown)
{
  const auto tp  = TimePoint(std::chrono::microseconds(-1500)); // 1.5 ms before the epoch
  const auto row = mock_sqlpp::ResultRow(CreatedAtField{tp, false});
  const TypeParam reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("created_at", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, -2);
}

TYPED_TEST(SqlppRowReaderBaseTest, NullTimePointIsAbsent)
{
  const auto row = mock_sqlpp::ResultRow(CreatedAtField{TimePoint{}, true});
  const TypeParam reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("created_at", val));
  EXPECT_FALSE(val.has_value());
}

// =============================================================================
// Multi-column rows
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, MultiColumnRow)
{
  const auto row = mock_sqlpp::ResultRow(IdField{1, false}, NameField{"Alice", false}, ActiveField{true, false});
  const TypeParam reader(row);

  std::optional<int64_t> id;
  std::optional<std::string> name;
  std::optional<bool> active;
  EXPECT_FALSE(reader.getInt64Field("id", id));
  EXPECT_FALSE(reader.getStringField("name", name));
  EXPECT_FALSE(reader.getBoolField("active", active));
  EXPECT_EQ(*id, 1);
  EXPECT_EQ(*name, "Alice");
  EXPECT_TRUE(*active);
}

TYPED_TEST(SqlppRowReaderBaseTest, MixOfNullAndNonNull)
{
  const auto row = mock_sqlpp::ResultRow(IdField{42, false}, NameField{"Bob", false}, NotesField{"", true}); // NULL
  const TypeParam reader(row);

  std::optional<int64_t> id;
  std::optional<std::string> name, notes;
  EXPECT_FALSE(reader.getInt64Field("id", id));
  EXPECT_FALSE(reader.getStringField("name", name));
  EXPECT_FALSE(reader.getStringField("notes", notes));
  EXPECT_EQ(*id, 42);
  EXPECT_EQ(*name, "Bob");
  EXPECT_FALSE(notes.has_value());
}

// =============================================================================
// JSON columns — nested objects and arrays via NlohmannJsonReader
// =============================================================================

BOXPP_MOCK_COLUMN(ColMeta, "meta");

using MetaField = mock_sqlpp::ResultField<ColMeta, std::string>;

BOXPP_MOCK_COLUMN(ColTags, "tags");

using TagsField = mock_sqlpp::ResultField<ColTags, std::string>;

TYPED_TEST(SqlppRowReaderBaseTest, JsonNestedObjectField)
{
  const auto row = mock_sqlpp::ResultRow(IdField{1, false}, MetaField{R"({"foo":"bar","num":42})", false});
  const TypeParam reader(row);

  EXPECT_FALSE(reader.isNestedObjectField("meta"));

  const std::unique_ptr<boxpp::DataReader> nested = reader.getNestedObjectField("meta");
  ASSERT_NE(nested, nullptr);

  std::optional<std::string> foo;
  EXPECT_FALSE(nested->getStringField("foo", foo));
  ASSERT_TRUE(foo.has_value());
  EXPECT_EQ(*foo, "bar");

  std::optional<int64_t> num;
  EXPECT_FALSE(nested->getInt64Field("num", num));
  ASSERT_TRUE(num.has_value());
  EXPECT_EQ(*num, 42);
}

TYPED_TEST(SqlppRowReaderBaseTest, JsonArrayField)
{
  const auto row = mock_sqlpp::ResultRow(TagsField{R"(["a","b","c"])", false});
  const TypeParam reader(row);

  EXPECT_FALSE(reader.isArrayField("tags"));

  std::uint64_t size = 0;
  EXPECT_FALSE(reader.getArrayFieldSize("tags", size));
  EXPECT_EQ(size, 3);

  const std::unique_ptr<boxpp::DataReader> elem = reader.getArrayFieldElement("tags", 0);
  ASSERT_NE(elem, nullptr);
}

TYPED_TEST(SqlppRowReaderBaseTest, NullJsonFieldIsAbsent)
{
  const auto row = mock_sqlpp::ResultRow(MetaField{"", true});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.isNestedObjectField("meta").has_value());
  EXPECT_EQ(reader.getNestedObjectField("meta"), nullptr);
}

TYPED_TEST(SqlppRowReaderBaseTest, NonJsonStringIsNotNestedObject)
{
  const auto row = mock_sqlpp::ResultRow(NameField{"plain text", false});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.isNestedObjectField("name").has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, IntFieldIsNotNestedObject)
{
  const auto row = mock_sqlpp::ResultRow(IdField{42, false});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.isNestedObjectField("id").has_value());
  EXPECT_EQ(reader.getNestedObjectField("id"), nullptr);
}

TYPED_TEST(SqlppRowReaderBaseTest, MissingFieldIsNotNestedObject)
{
  const auto row = mock_sqlpp::ResultRow(IdField{1, false});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.isNestedObjectField("missing").has_value());
  EXPECT_EQ(reader.getNestedObjectField("missing"), nullptr);
}

TYPED_TEST(SqlppRowReaderBaseTest, MissingFieldIsNotArray)
{
  const auto row = mock_sqlpp::ResultRow(IdField{1, false});
  const TypeParam reader(row);

  EXPECT_TRUE(reader.isArrayField("missing").has_value());
  std::uint64_t size = 0;
  EXPECT_TRUE(reader.getArrayFieldSize("missing", size));
  EXPECT_EQ(reader.getArrayFieldElement("missing", 0), nullptr);
}

// =============================================================================
// getMimeType
// =============================================================================

// =============================================================================
// Edge cases
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, EmptyStringField)
{
  const auto row = mock_sqlpp::ResultRow(NameField{"", false});
  const TypeParam reader(row);

  std::optional<std::string> val;
  EXPECT_FALSE(reader.getStringField("name", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "");
}

TYPED_TEST(SqlppRowReaderBaseTest, ZeroValues)
{
  const auto row = mock_sqlpp::ResultRow(IdField{0, false}, PriceField{0.0, false}, ActiveField{false, false});
  const TypeParam reader(row);

  std::optional<int64_t> i;
  std::optional<double> d;
  std::optional<bool> b;
  EXPECT_FALSE(reader.getInt64Field("id", i));
  EXPECT_FALSE(reader.getF64Field("price", d));
  EXPECT_FALSE(reader.getBoolField("active", b));
  EXPECT_EQ(*i, 0);
  EXPECT_DOUBLE_EQ(*d, 0.0);
  EXPECT_FALSE(*b);
}

TYPED_TEST(SqlppRowReaderBaseTest, MaxMinValues)
{
  using MaxField  = mock_sqlpp::ResultField<ColId, int64_t>;
  using UMaxField = mock_sqlpp::ResultField<ColCount, uint64_t>;

  const auto row = mock_sqlpp::ResultRow(MaxField{std::numeric_limits<int64_t>::max(), false}, UMaxField{std::numeric_limits<uint64_t>::max(), false});
  const TypeParam reader(row);

  std::optional<int64_t> maxI;
  std::optional<uint64_t> maxU;
  EXPECT_FALSE(reader.getInt64Field("id", maxI));
  EXPECT_FALSE(reader.getUInt64Field("count", maxU));
  EXPECT_EQ(*maxI, std::numeric_limits<int64_t>::max());
  EXPECT_EQ(*maxU, std::numeric_limits<uint64_t>::max());
}

TYPED_TEST(SqlppRowReaderBaseTest, UInt64ToUInt32InRange)
{
  const auto row = mock_sqlpp::ResultRow(ValU64Field{255, false});
  const TypeParam reader(row);

  std::optional<uint32_t> val;
  EXPECT_FALSE(reader.getUInt32Field("val", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 255u);
}

TYPED_TEST(SqlppRowReaderBaseTest, UInt64ToUInt32OutOfRange)
{
  const auto row = mock_sqlpp::ResultRow(ValU64Field{static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()) + 1, false});
  const TypeParam reader(row);

  std::optional<uint32_t> val;
  const std::optional<std::string> error = reader.getUInt32Field("val", val);
  EXPECT_TRUE(error.has_value());
}

// =============================================================================
// Copy and move semantics
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, CopyReader)
{
  const auto row = mock_sqlpp::ResultRow(IdField{42, false}, NameField{"test", false});
  const TypeParam reader(row);
  const TypeParam copy = reader;

  std::optional<int64_t> id;
  std::optional<std::string> name;
  EXPECT_FALSE(copy.getInt64Field("id", id));
  EXPECT_FALSE(copy.getStringField("name", name));
  EXPECT_EQ(*id, 42);
  EXPECT_EQ(*name, "test");
}

TYPED_TEST(SqlppRowReaderBaseTest, MoveReader)
{
  const auto row = mock_sqlpp::ResultRow(IdField{42, false}, NameField{"test", false});
  TypeParam reader(row);
  const TypeParam moved = std::move(reader);

  std::optional<int64_t> id;
  std::optional<std::string> name;
  EXPECT_FALSE(moved.getInt64Field("id", id));
  EXPECT_FALSE(moved.getStringField("name", name));
  EXPECT_EQ(*id, 42);
  EXPECT_EQ(*name, "test");
}

// =============================================================================
// Integration: create TestModel from the row readers
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, CreateTestModelFromReader)
{
  const auto row = mock_sqlpp::ResultRow(IdField{42, false}, TitleField{"Hello World", false}, NotesField{"Some notes", false});
  TypeParam reader(row);

  const auto [model, err] = TestModelValidator::read(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->id(), 42);
  EXPECT_EQ(model->title(), "Hello World");
  ASSERT_TRUE(model->notes().has_value());
  EXPECT_EQ(*model->notes(), "Some notes");
}

TYPED_TEST(SqlppRowReaderBaseTest, CreateTestModelWithNullNotes)
{
  const auto row = mock_sqlpp::ResultRow(IdField{7, false}, TitleField{"Test", false}, NotesField{"", true});
  TypeParam reader(row);

  const auto [model, err] = TestModelValidator::read(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->id(), 7);
  EXPECT_EQ(model->title(), "Test");
  EXPECT_FALSE(model->notes().has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, CreateTestModelWithMissingNotes)
{
  // Only id and title — no notes column in the row at all
  const auto row = mock_sqlpp::ResultRow(IdField{7, false}, TitleField{"Test", false});
  TypeParam reader(row);

  const auto [model, err] = TestModelValidator::read(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->id(), 7);
  EXPECT_EQ(model->title(), "Test");
  EXPECT_FALSE(model->notes().has_value());
}

TYPED_TEST(SqlppRowReaderBaseTest, CreateTestModelValidationFailure)
{
  // Missing required "id" and "title" fields
  const auto row = mock_sqlpp::ResultRow(NotesField{"just notes", false});
  TypeParam reader(row);

  const auto [model, error] = TestModelValidator::read(reader);

  EXPECT_TRUE(error.has_value());
  EXPECT_EQ(model, nullptr);
}

// =============================================================================
// Integration: create Address model from the row readers
// =============================================================================

TYPED_TEST(SqlppRowReaderBaseTest, CreateAddressFromReader)
{
  const auto row = mock_sqlpp::ResultRow(StreetField{"123 Main St", false}, CityField{"Springfield", false}, ZipcodeField{"12345", false});
  TypeParam reader(row);

  const auto [model, err] = AddressValidator::read(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  ASSERT_TRUE(model->street().has_value());
  EXPECT_EQ(*model->street(), "123 Main St");
  EXPECT_EQ(model->city(), "Springfield");
  ASSERT_TRUE(model->zipcode().has_value());
  EXPECT_EQ(*model->zipcode(), "12345");
}

TYPED_TEST(SqlppRowReaderBaseTest, CreateAddressWithNullOptionals)
{
  const auto row = mock_sqlpp::ResultRow(StreetField{"", true}, CityField{"NYC", false}, ZipcodeField{"", true});
  TypeParam reader(row);

  const auto [model, err] = AddressValidator::read(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  EXPECT_FALSE(model->street().has_value());
  EXPECT_EQ(model->city(), "NYC");
  EXPECT_FALSE(model->zipcode().has_value());
}
