#include "models/AddressValidator.hpp"
#include "models/TestModelValidator.hpp"

#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <tuple>

#include <boxpp/adapters/sqlpp/sqlpp_row_reader.hpp>
#include <gtest/gtest.h>

using namespace boxpp;

// =============================================================================
// Mock sqlpp11 types — mirror the real _alias_t / _apply() / .value() /
// .is_null() structure without including any sqlpp11 headers.
// =============================================================================

namespace mock_sqlpp {

/// A result field that mimics sqlpp11's result_field_t.
/// AliasTag must provide: static constexpr const char _literal[];
template <typename AliasTag, typename CppType> struct ResultField {
  struct _alias_t : AliasTag {};

  CppType val_{};
  bool null_ = false;

  CppType value() const { return val_; }
  bool is_null() const { return null_; }
};

/// A result row that mimics sqlpp11's result_row_t._apply() mechanism.
template <typename... Fields> struct ResultRow {
  std::tuple<Fields...> fields_;

  explicit ResultRow(Fields... fs) : fields_(std::move(fs)...) {}

  template <typename Callable> void _apply(const Callable &callable) const {
    std::apply([&callable](const auto &...fs) { (callable(fs), ...); },
               fields_);
  }
};

template <typename... Fields> ResultRow<Fields...> makeRow(Fields... fs) {
  return ResultRow<Fields...>(std::move(fs)...);
}

} // namespace mock_sqlpp

// =============================================================================
// Column alias tags — each provides _literal matching a SQL column name
// =============================================================================

struct ColId {
  static constexpr const char _literal[] = "id";
};
struct ColTitle {
  static constexpr const char _literal[] = "title";
};
struct ColNotes {
  static constexpr const char _literal[] = "notes";
};
struct ColStreet {
  static constexpr const char _literal[] = "street";
};
struct ColCity {
  static constexpr const char _literal[] = "city";
};
struct ColZipcode {
  static constexpr const char _literal[] = "zipcode";
};
struct ColCount {
  static constexpr const char _literal[] = "count";
};
struct ColPrice {
  static constexpr const char _literal[] = "price";
};
struct ColRate {
  static constexpr const char _literal[] = "rate";
};
struct ColActive {
  static constexpr const char _literal[] = "active";
};
struct ColName {
  static constexpr const char _literal[] = "name";
};
struct ColCreatedAt {
  static constexpr const char _literal[] = "created_at";
};
struct ColVal {
  static constexpr const char _literal[] = "val";
};

// Convenience aliases
using IdField = mock_sqlpp::ResultField<ColId, int64_t>;
using TitleField = mock_sqlpp::ResultField<ColTitle, std::string>;
using NotesField = mock_sqlpp::ResultField<ColNotes, std::string>;
using StreetField = mock_sqlpp::ResultField<ColStreet, std::string>;
using CityField = mock_sqlpp::ResultField<ColCity, std::string>;
using ZipcodeField = mock_sqlpp::ResultField<ColZipcode, std::string>;
using CountField = mock_sqlpp::ResultField<ColCount, int64_t>;
using PriceField = mock_sqlpp::ResultField<ColPrice, double>;
using RateField = mock_sqlpp::ResultField<ColRate, float>;
using ActiveField = mock_sqlpp::ResultField<ColActive, bool>;
using NameField = mock_sqlpp::ResultField<ColName, std::string>;
using UCountField = mock_sqlpp::ResultField<ColCount, uint64_t>;
using ValI64Field = mock_sqlpp::ResultField<ColVal, int64_t>;
using ValU64Field = mock_sqlpp::ResultField<ColVal, uint64_t>;
using ValI32Field = mock_sqlpp::ResultField<ColVal, int32_t>;
using ValDblField = mock_sqlpp::ResultField<ColVal, double>;

using TimePoint = std::chrono::time_point<std::chrono::system_clock,
                                          std::chrono::microseconds>;
using CreatedAtField = mock_sqlpp::ResultField<ColCreatedAt, TimePoint>;

// =============================================================================
// Basic scalar tests
// =============================================================================

TEST(SqlppRowReaderTest, StoresInt64Value) {
  auto row = mock_sqlpp::makeRow(IdField{42, false});
  SqlppRowReader reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("id", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 42);
}

TEST(SqlppRowReaderTest, StoresUInt64Value) {
  auto row = mock_sqlpp::makeRow(UCountField{999, false});
  SqlppRowReader reader(row);

  std::optional<uint64_t> val;
  EXPECT_FALSE(reader.getUInt64Field("count", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 999u);
}

TEST(SqlppRowReaderTest, StoresDoubleValue) {
  auto row = mock_sqlpp::makeRow(PriceField{19.99, false});
  SqlppRowReader reader(row);

  std::optional<double> val;
  EXPECT_FALSE(reader.getF64Field("price", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_DOUBLE_EQ(*val, 19.99);
}

TEST(SqlppRowReaderTest, StoresStringValue) {
  auto row = mock_sqlpp::makeRow(NameField{"Alice", false});
  SqlppRowReader reader(row);

  std::optional<std::string> val;
  EXPECT_FALSE(reader.getStringField("name", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "Alice");
}

TEST(SqlppRowReaderTest, StoresBoolValue) {
  auto row = mock_sqlpp::makeRow(ActiveField{true, false});
  SqlppRowReader reader(row);

  std::optional<bool> val;
  EXPECT_FALSE(reader.getBoolField("active", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_TRUE(*val);
}

TEST(SqlppRowReaderTest, StoresFloatAsDouble) {
  auto row = mock_sqlpp::makeRow(RateField{0.5f, false});
  SqlppRowReader reader(row);

  // float from sqlpp11 is stored; reading as f32 or f64 should work
  std::optional<float> val;
  EXPECT_FALSE(reader.getF32Field("rate", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_FLOAT_EQ(*val, 0.5f);
}

// =============================================================================
// Null handling — SQL NULL ≡ absent field
// =============================================================================

TEST(SqlppRowReaderTest, NullFieldIsAbsent) {
  auto row = mock_sqlpp::makeRow(NotesField{"", true});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.hasField("notes")); // absent → error

  std::optional<std::string> val;
  EXPECT_FALSE(reader.getStringField("notes", val));
  EXPECT_FALSE(val.has_value());
}

TEST(SqlppRowReaderTest, NonNullFieldIsPresent) {
  auto row = mock_sqlpp::makeRow(NotesField{"hello", false});
  SqlppRowReader reader(row);

  EXPECT_FALSE(reader.hasField("notes"));

  std::optional<std::string> val;
  EXPECT_FALSE(reader.getStringField("notes", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "hello");
}

TEST(SqlppRowReaderTest, NullIntFieldIsAbsent) {
  auto row = mock_sqlpp::makeRow(CountField{0, true});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.hasField("count"));

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("count", val));
  EXPECT_FALSE(val.has_value());
}

// =============================================================================
// Missing field handling
// =============================================================================

TEST(SqlppRowReaderTest, MissingFieldReturnsNullopt) {
  auto row = mock_sqlpp::makeRow(IdField{1, false});
  SqlppRowReader reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("nonexistent", val));
  EXPECT_FALSE(val.has_value());
}

TEST(SqlppRowReaderTest, HasFieldForExistingField) {
  auto row = mock_sqlpp::makeRow(IdField{1, false});
  SqlppRowReader reader(row);

  EXPECT_FALSE(reader.hasField("id"));
}

TEST(SqlppRowReaderTest, HasFieldForMissingField) {
  auto row = mock_sqlpp::makeRow(IdField{1, false});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.hasField("nope"));
}

// =============================================================================
// Numeric type widening / narrowing
// =============================================================================

TEST(SqlppRowReaderTest, WidenInt32ToInt64) {
  auto row = mock_sqlpp::makeRow(ValI32Field{42, false});
  SqlppRowReader reader(row);

  std::optional<int64_t> result;
  EXPECT_FALSE(reader.getInt64Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 42);
}

TEST(SqlppRowReaderTest, NarrowInt64ToInt32InRange) {
  auto row = mock_sqlpp::makeRow(ValI64Field{100, false});
  SqlppRowReader reader(row);

  std::optional<int32_t> result;
  EXPECT_FALSE(reader.getInt32Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 100);
}

TEST(SqlppRowReaderTest, NarrowInt64ToInt8OutOfRange) {
  auto row = mock_sqlpp::makeRow(ValI64Field{200, false});
  SqlppRowReader reader(row);

  std::optional<int8_t> result;
  auto err = reader.getInt8Field("val", result);
  EXPECT_TRUE(err.has_value());
}

TEST(SqlppRowReaderTest, UnsignedToSignedConversionInRange) {
  auto row = mock_sqlpp::makeRow(ValU64Field{100, false});
  SqlppRowReader reader(row);

  std::optional<int64_t> result;
  EXPECT_FALSE(reader.getInt64Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 100);
}

TEST(SqlppRowReaderTest, UnsignedToSignedOverflow) {
  auto row = mock_sqlpp::makeRow(ValU64Field{
      static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1, false});
  SqlppRowReader reader(row);

  std::optional<int64_t> result;
  auto err = reader.getInt64Field("val", result);
  EXPECT_TRUE(err.has_value());
}

TEST(SqlppRowReaderTest, SignedNegativeToUnsignedFails) {
  auto row = mock_sqlpp::makeRow(ValI64Field{-5, false});
  SqlppRowReader reader(row);

  std::optional<uint64_t> result;
  auto err = reader.getUInt64Field("val", result);
  EXPECT_TRUE(err.has_value());
}

TEST(SqlppRowReaderTest, DoubleToInt64ExactConversion) {
  auto row = mock_sqlpp::makeRow(ValDblField{42.0, false});
  SqlppRowReader reader(row);

  std::optional<int64_t> result;
  EXPECT_FALSE(reader.getInt64Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 42);
}

TEST(SqlppRowReaderTest, DoubleToInt64FractionalFails) {
  auto row = mock_sqlpp::makeRow(ValDblField{42.5, false});
  SqlppRowReader reader(row);

  std::optional<int64_t> result;
  auto err = reader.getInt64Field("val", result);
  EXPECT_TRUE(err.has_value());
}

TEST(SqlppRowReaderTest, Int64ToDoubleWidening) {
  auto row = mock_sqlpp::makeRow(ValI64Field{42, false});
  SqlppRowReader reader(row);

  std::optional<double> result;
  EXPECT_FALSE(reader.getF64Field("val", result));
  ASSERT_TRUE(result.has_value());
  EXPECT_DOUBLE_EQ(*result, 42.0);
}

// =============================================================================
// Type mismatch errors
// =============================================================================

TEST(SqlppRowReaderTest, StringFieldAsIntReturnsError) {
  auto row = mock_sqlpp::makeRow(NameField{"hello", false});
  SqlppRowReader reader(row);

  std::optional<int64_t> val;
  auto err = reader.getInt64Field("name", val);
  EXPECT_TRUE(err.has_value());
}

TEST(SqlppRowReaderTest, IntFieldAsStringReturnsError) {
  auto row = mock_sqlpp::makeRow(IdField{42, false});
  SqlppRowReader reader(row);

  std::optional<std::string> val;
  auto err = reader.getStringField("id", val);
  EXPECT_TRUE(err.has_value());
}

TEST(SqlppRowReaderTest, IntFieldAsBoolReturnsError) {
  auto row = mock_sqlpp::makeRow(IdField{1, false});
  SqlppRowReader reader(row);

  std::optional<bool> val;
  auto err = reader.getBoolField("id", val);
  EXPECT_TRUE(err.has_value());
}

TEST(SqlppRowReaderTest, BoolFieldAsIntReturnsError) {
  auto row = mock_sqlpp::makeRow(ActiveField{true, false});
  SqlppRowReader reader(row);

  std::optional<int64_t> val;
  auto err = reader.getInt64Field("active", val);
  EXPECT_TRUE(err.has_value());
}

// =============================================================================
// isStringField / isBoolField
// =============================================================================

TEST(SqlppRowReaderTest, IsStringFieldTrue) {
  auto row = mock_sqlpp::makeRow(NameField{"test", false});
  SqlppRowReader reader(row);

  EXPECT_FALSE(reader.isStringField("name"));
}

TEST(SqlppRowReaderTest, IsStringFieldFalse) {
  auto row = mock_sqlpp::makeRow(IdField{1, false});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.isStringField("id"));
}

TEST(SqlppRowReaderTest, IsBoolFieldTrue) {
  auto row = mock_sqlpp::makeRow(ActiveField{true, false});
  SqlppRowReader reader(row);

  EXPECT_FALSE(reader.isBoolField("active"));
}

TEST(SqlppRowReaderTest, IsBoolFieldFalse) {
  auto row = mock_sqlpp::makeRow(NameField{"test", false});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.isBoolField("name"));
}

// =============================================================================
// chrono time_point → int64_t (time_since_epoch count)
// =============================================================================

TEST(SqlppRowReaderTest, TimePointStoredAsEpochCount) {
  // 1700000000 seconds = 1700000000000000 microseconds (TimePoint uses µs)
  auto tp = TimePoint(std::chrono::seconds(1700000000));
  auto row = mock_sqlpp::makeRow(CreatedAtField{tp, false});
  SqlppRowReader reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("created_at", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 1700000000000000);
}

TEST(SqlppRowReaderTest, NullTimePointIsAbsent) {
  auto row = mock_sqlpp::makeRow(CreatedAtField{TimePoint{}, true});
  SqlppRowReader reader(row);

  std::optional<int64_t> val;
  EXPECT_FALSE(reader.getInt64Field("created_at", val));
  EXPECT_FALSE(val.has_value());
}

// =============================================================================
// Multi-column rows
// =============================================================================

TEST(SqlppRowReaderTest, MultiColumnRow) {
  auto row = mock_sqlpp::makeRow(IdField{1, false}, NameField{"Alice", false},
                                 ActiveField{true, false});
  SqlppRowReader reader(row);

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

TEST(SqlppRowReaderTest, MixOfNullAndNonNull) {
  auto row = mock_sqlpp::makeRow(IdField{42, false}, NameField{"Bob", false},
                                 NotesField{"", true}); // NULL
  SqlppRowReader reader(row);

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

struct ColMeta {
  static constexpr const char _literal[] = "meta";
};
using MetaField = mock_sqlpp::ResultField<ColMeta, std::string>;

struct ColTags {
  static constexpr const char _literal[] = "tags";
};
using TagsField = mock_sqlpp::ResultField<ColTags, std::string>;

TEST(SqlppRowReaderTest, JsonNestedObjectField) {
  auto row = mock_sqlpp::makeRow(IdField{1, false},
                                 MetaField{R"({"foo":"bar","num":42})", false});
  SqlppRowReader reader(row);

  EXPECT_FALSE(reader.isNestedObjectField("meta"));

  auto nested = reader.getNestedObjectField("meta");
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

TEST(SqlppRowReaderTest, JsonArrayField) {
  auto row = mock_sqlpp::makeRow(TagsField{R"(["a","b","c"])", false});
  SqlppRowReader reader(row);

  EXPECT_FALSE(reader.isArrayField("tags"));

  size_t size = 0;
  EXPECT_FALSE(reader.getArrayFieldSize("tags", size));
  EXPECT_EQ(size, 3);

  auto elem = reader.getArrayFieldElement("tags", 0);
  ASSERT_NE(elem, nullptr);
}

TEST(SqlppRowReaderTest, NullJsonFieldIsAbsent) {
  auto row = mock_sqlpp::makeRow(MetaField{"", true});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.isNestedObjectField("meta").has_value());
  EXPECT_EQ(reader.getNestedObjectField("meta"), nullptr);
}

TEST(SqlppRowReaderTest, NonJsonStringIsNotNestedObject) {
  auto row = mock_sqlpp::makeRow(NameField{"plain text", false});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.isNestedObjectField("name").has_value());
}

TEST(SqlppRowReaderTest, IntFieldIsNotNestedObject) {
  auto row = mock_sqlpp::makeRow(IdField{42, false});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.isNestedObjectField("id").has_value());
  EXPECT_EQ(reader.getNestedObjectField("id"), nullptr);
}

TEST(SqlppRowReaderTest, MissingFieldIsNotNestedObject) {
  auto row = mock_sqlpp::makeRow(IdField{1, false});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.isNestedObjectField("missing").has_value());
  EXPECT_EQ(reader.getNestedObjectField("missing"), nullptr);
}

TEST(SqlppRowReaderTest, MissingFieldIsNotArray) {
  auto row = mock_sqlpp::makeRow(IdField{1, false});
  SqlppRowReader reader(row);

  EXPECT_TRUE(reader.isArrayField("missing").has_value());
  size_t size = 0;
  EXPECT_TRUE(reader.getArrayFieldSize("missing", size));
  EXPECT_EQ(reader.getArrayFieldElement("missing", 0), nullptr);
}

// =============================================================================
// getMimeType
// =============================================================================

TEST(SqlppRowReaderTest, MimeType) {
  auto row = mock_sqlpp::makeRow(IdField{1, false});
  SqlppRowReader reader(row);

  EXPECT_EQ(reader.getMimeType(), "application/x-sqlpp-row");
}

// =============================================================================
// Edge cases
// =============================================================================

TEST(SqlppRowReaderTest, EmptyStringField) {
  auto row = mock_sqlpp::makeRow(NameField{"", false});
  SqlppRowReader reader(row);

  std::optional<std::string> val;
  EXPECT_FALSE(reader.getStringField("name", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, "");
}

TEST(SqlppRowReaderTest, ZeroValues) {
  auto row = mock_sqlpp::makeRow(IdField{0, false}, PriceField{0.0, false},
                                 ActiveField{false, false});
  SqlppRowReader reader(row);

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

TEST(SqlppRowReaderTest, MaxMinValues) {
  using MaxField = mock_sqlpp::ResultField<ColId, int64_t>;
  using UMaxField = mock_sqlpp::ResultField<ColCount, uint64_t>;

  auto row = mock_sqlpp::makeRow(
      MaxField{std::numeric_limits<int64_t>::max(), false},
      UMaxField{std::numeric_limits<uint64_t>::max(), false});
  SqlppRowReader reader(row);

  std::optional<int64_t> max_i;
  std::optional<uint64_t> max_u;
  EXPECT_FALSE(reader.getInt64Field("id", max_i));
  EXPECT_FALSE(reader.getUInt64Field("count", max_u));
  EXPECT_EQ(*max_i, std::numeric_limits<int64_t>::max());
  EXPECT_EQ(*max_u, std::numeric_limits<uint64_t>::max());
}

TEST(SqlppRowReaderTest, UInt64ToUInt32InRange) {
  auto row = mock_sqlpp::makeRow(ValU64Field{255, false});
  SqlppRowReader reader(row);

  std::optional<uint32_t> val;
  EXPECT_FALSE(reader.getUInt32Field("val", val));
  ASSERT_TRUE(val.has_value());
  EXPECT_EQ(*val, 255u);
}

TEST(SqlppRowReaderTest, UInt64ToUInt32OutOfRange) {
  auto row = mock_sqlpp::makeRow(ValU64Field{
      static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()) + 1, false});
  SqlppRowReader reader(row);

  std::optional<uint32_t> val;
  auto err = reader.getUInt32Field("val", val);
  EXPECT_TRUE(err.has_value());
}

// =============================================================================
// Copy and move semantics
// =============================================================================

TEST(SqlppRowReaderTest, CopyReader) {
  auto row = mock_sqlpp::makeRow(IdField{42, false}, NameField{"test", false});
  SqlppRowReader reader(row);
  SqlppRowReader copy = reader;

  std::optional<int64_t> id;
  std::optional<std::string> name;
  EXPECT_FALSE(copy.getInt64Field("id", id));
  EXPECT_FALSE(copy.getStringField("name", name));
  EXPECT_EQ(*id, 42);
  EXPECT_EQ(*name, "test");
}

TEST(SqlppRowReaderTest, MoveReader) {
  auto row = mock_sqlpp::makeRow(IdField{42, false}, NameField{"test", false});
  SqlppRowReader reader(row);
  SqlppRowReader moved = std::move(reader);

  std::optional<int64_t> id;
  std::optional<std::string> name;
  EXPECT_FALSE(moved.getInt64Field("id", id));
  EXPECT_FALSE(moved.getStringField("name", name));
  EXPECT_EQ(*id, 42);
  EXPECT_EQ(*name, "test");
}

// =============================================================================
// Integration: create TestModel from SqlppRowReader
// =============================================================================

TEST(SqlppRowReaderTest, CreateTestModelFromReader) {
  auto row =
      mock_sqlpp::makeRow(IdField{42, false}, TitleField{"Hello World", false},
                          NotesField{"Some notes", false});
  SqlppRowReader reader(row);

  auto [model, err] = TestModelValidator::create(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->id(), 42);
  EXPECT_EQ(model->title(), "Hello World");
  ASSERT_TRUE(model->notes().has_value());
  EXPECT_EQ(*model->notes(), "Some notes");
}

TEST(SqlppRowReaderTest, CreateTestModelWithNullNotes) {
  auto row = mock_sqlpp::makeRow(IdField{7, false}, TitleField{"Test", false},
                                 NotesField{"", true});
  SqlppRowReader reader(row);

  auto [model, err] = TestModelValidator::create(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->id(), 7);
  EXPECT_EQ(model->title(), "Test");
  EXPECT_FALSE(model->notes().has_value());
}

TEST(SqlppRowReaderTest, CreateTestModelWithMissingNotes) {
  // Only id and title — no notes column in the row at all
  auto row = mock_sqlpp::makeRow(IdField{7, false}, TitleField{"Test", false});
  SqlppRowReader reader(row);

  auto [model, err] = TestModelValidator::create(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->id(), 7);
  EXPECT_EQ(model->title(), "Test");
  EXPECT_FALSE(model->notes().has_value());
}

TEST(SqlppRowReaderTest, CreateTestModelValidationFailure) {
  // Missing required "id" and "title" fields
  auto row = mock_sqlpp::makeRow(NotesField{"just notes", false});
  SqlppRowReader reader(row);

  auto [model, err] = TestModelValidator::create(reader);

  EXPECT_TRUE(err.has_value());
  EXPECT_EQ(model, nullptr);
}

// =============================================================================
// Integration: create Address model from SqlppRowReader
// =============================================================================

TEST(SqlppRowReaderTest, CreateAddressFromReader) {
  auto row = mock_sqlpp::makeRow(StreetField{"123 Main St", false},
                                 CityField{"Springfield", false},
                                 ZipcodeField{"12345", false});
  SqlppRowReader reader(row);

  auto [model, err] = AddressValidator::create(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  ASSERT_TRUE(model->street().has_value());
  EXPECT_EQ(*model->street(), "123 Main St");
  EXPECT_EQ(model->city(), "Springfield");
  ASSERT_TRUE(model->zipcode().has_value());
  EXPECT_EQ(*model->zipcode(), "12345");
}

TEST(SqlppRowReaderTest, CreateAddressWithNullOptionals) {
  auto row = mock_sqlpp::makeRow(StreetField{"", true}, CityField{"NYC", false},
                                 ZipcodeField{"", true});
  SqlppRowReader reader(row);

  auto [model, err] = AddressValidator::create(reader);

  ASSERT_FALSE(err.has_value()) << "Unexpected error: " << err.value_or("");
  ASSERT_NE(model, nullptr);
  EXPECT_FALSE(model->street().has_value());
  EXPECT_EQ(model->city(), "NYC");
  EXPECT_FALSE(model->zipcode().has_value());
}
