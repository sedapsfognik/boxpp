#include <cstdint>
#include <limits>
#include <string>

#include <boxpp/adapters/sqlpp/sqlpp_row_writer.hpp>
#include <gtest/gtest.h>

using namespace boxpp;
using FieldValue = SqlppRowWriter::FieldValue;

// =============================================================================
// Helper — extract typed value from the variant
// =============================================================================

template <typename T>
T getField(const SqlppRowWriter &w, const std::string &name) {
  auto it = w.fields().find(name);
  if (it == w.fields().end())
    throw std::runtime_error("field not found: " + name);
  return std::get<T>(it->second);
}

// =============================================================================
// Construction tests
// =============================================================================

TEST(SqlppRowWriterTest, DefaultConstructIsInsertMode) {
  SqlppRowWriter writer;
  EXPECT_FALSE(writer.isUpdate());
  EXPECT_TRUE(writer.empty());
  EXPECT_EQ(writer.size(), 0u);
}

TEST(SqlppRowWriterTest, IdConstructIsUpdateMode) {
  SqlppRowWriter writer(42);
  EXPECT_TRUE(writer.isUpdate());
  EXPECT_EQ(writer.updateId(), std::optional<uint64_t>{42u});
  EXPECT_TRUE(writer.empty());
}

TEST(SqlppRowWriterTest, UpdateIdReturnsNulloptInInsertMode) {
  SqlppRowWriter writer;
  EXPECT_FALSE(writer.updateId().has_value());
}

// =============================================================================
// getMimeType
// =============================================================================

TEST(SqlppRowWriterTest, GetMimeType) {
  SqlppRowWriter writer;
  EXPECT_EQ(writer.getMimeType(), "application/x-sqlpp-row");
}

// =============================================================================
// skip() tests
// =============================================================================

TEST(SqlppRowWriterTest, SkipExcludesFields) {
  SqlppRowWriter writer;
  writer.skip({"id", "created_at"});
  writer.setUInt64Field("id", 1);
  writer.setStringField("name", "test");
  writer.setInt64Field("created_at", 12345);
  writer.setInt32Field("buy_in", 1000);

  EXPECT_EQ(writer.size(), 2u);
  EXPECT_EQ(writer.fields().count("id"), 0u);
  EXPECT_EQ(writer.fields().count("created_at"), 0u);
  EXPECT_EQ(getField<std::string>(writer, "name"), "test");
  EXPECT_EQ(getField<int64_t>(writer, "buy_in"), 1000);
}

TEST(SqlppRowWriterTest, SkipDoesNotAffectNonSkippedFields) {
  SqlppRowWriter writer;
  writer.skip({"x"});
  writer.setInt32Field("a", 1);
  writer.setInt32Field("x", 99);
  writer.setInt32Field("b", 2);
  EXPECT_EQ(writer.size(), 2u);
  EXPECT_EQ(writer.fields().count("x"), 0u);
  EXPECT_EQ(getField<int64_t>(writer, "a"), 1);
  EXPECT_EQ(getField<int64_t>(writer, "b"), 2);
}

TEST(SqlppRowWriterTest, SkipStringField) {
  SqlppRowWriter writer;
  writer.skip({"secret"});
  writer.setStringField("secret", "password");
  writer.setStringField("name", "visible");
  EXPECT_EQ(writer.size(), 1u);
  EXPECT_EQ(writer.fields().count("secret"), 0u);
  EXPECT_EQ(getField<std::string>(writer, "name"), "visible");
}

TEST(SqlppRowWriterTest, SkipRawJsonField) {
  SqlppRowWriter writer;
  writer.skip({"metadata"});
  writer.setRawJsonField("metadata", R"({"key":"val"})");
  writer.setInt32Field("id_val", 1);
  EXPECT_EQ(writer.size(), 1u);
  EXPECT_EQ(writer.fields().count("metadata"), 0u);
}

TEST(SqlppRowWriterTest, SkipBoolField) {
  SqlppRowWriter writer;
  writer.skip({"flag"});
  writer.setBoolField("flag", true);
  writer.setInt32Field("x", 1);
  EXPECT_EQ(writer.size(), 1u);
  EXPECT_EQ(writer.fields().count("flag"), 0u);
}

TEST(SqlppRowWriterTest, SkipFloatField) {
  SqlppRowWriter writer;
  writer.skip({"rate"});
  writer.setF64Field("rate", 3.14);
  writer.setInt32Field("x", 1);
  EXPECT_EQ(writer.size(), 1u);
  EXPECT_EQ(writer.fields().count("rate"), 0u);
}

// =============================================================================
// Integer fields — all widths stored correctly
// =============================================================================

TEST(SqlppRowWriterTest, Int8Field) {
  SqlppRowWriter writer;
  writer.setInt8Field("val", -42);
  EXPECT_EQ(getField<int64_t>(writer, "val"), -42);
}

TEST(SqlppRowWriterTest, Int16Field) {
  SqlppRowWriter writer;
  writer.setInt16Field("val", -1000);
  EXPECT_EQ(getField<int64_t>(writer, "val"), -1000);
}

TEST(SqlppRowWriterTest, Int32Field) {
  SqlppRowWriter writer;
  writer.setInt32Field("val", 2147483647);
  EXPECT_EQ(getField<int64_t>(writer, "val"), 2147483647);
}

TEST(SqlppRowWriterTest, Int64Field) {
  SqlppRowWriter writer;
  writer.setInt64Field("val", INT64_MAX);
  EXPECT_EQ(getField<int64_t>(writer, "val"), INT64_MAX);
}

TEST(SqlppRowWriterTest, UInt8Field) {
  SqlppRowWriter writer;
  writer.setUInt8Field("val", 255);
  EXPECT_EQ(getField<uint64_t>(writer, "val"), 255u);
}

TEST(SqlppRowWriterTest, UInt16Field) {
  SqlppRowWriter writer;
  writer.setUInt16Field("val", 65535);
  EXPECT_EQ(getField<uint64_t>(writer, "val"), 65535u);
}

TEST(SqlppRowWriterTest, UInt32Field) {
  SqlppRowWriter writer;
  writer.setUInt32Field("val", 4294967295u);
  EXPECT_EQ(getField<uint64_t>(writer, "val"), 4294967295u);
}

TEST(SqlppRowWriterTest, UInt64Field) {
  SqlppRowWriter writer;
  writer.setUInt64Field("val", UINT64_MAX);
  EXPECT_EQ(getField<uint64_t>(writer, "val"), UINT64_MAX);
}

// =============================================================================
// Bool fields
// =============================================================================

TEST(SqlppRowWriterTest, BoolTrue) {
  SqlppRowWriter writer;
  writer.setBoolField("active", true);
  EXPECT_EQ(getField<bool>(writer, "active"), true);
}

TEST(SqlppRowWriterTest, BoolFalse) {
  SqlppRowWriter writer;
  writer.setBoolField("active", false);
  EXPECT_EQ(getField<bool>(writer, "active"), false);
}

// =============================================================================
// Floating-point fields
// =============================================================================

TEST(SqlppRowWriterTest, F32Field) {
  SqlppRowWriter writer;
  writer.setF32Field("rate", 5.5f);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rate"), 5.5);
}

TEST(SqlppRowWriterTest, F64Field) {
  SqlppRowWriter writer;
  writer.setF64Field("rate", 3.14);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rate"), 3.14);
}

TEST(SqlppRowWriterTest, F64Zero) {
  SqlppRowWriter writer;
  writer.setF64Field("rate", 0.0);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rate"), 0.0);
}

TEST(SqlppRowWriterTest, F64Negative) {
  SqlppRowWriter writer;
  writer.setF64Field("rate", -9.99);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rate"), -9.99);
}

// =============================================================================
// String fields
// =============================================================================

TEST(SqlppRowWriterTest, StringField) {
  SqlppRowWriter writer;
  writer.setStringField("name", "Alice");
  EXPECT_EQ(getField<std::string>(writer, "name"), "Alice");
}

TEST(SqlppRowWriterTest, EmptyString) {
  SqlppRowWriter writer;
  writer.setStringField("name", "");
  EXPECT_EQ(getField<std::string>(writer, "name"), "");
}

TEST(SqlppRowWriterTest, StringWithSpecialChars) {
  SqlppRowWriter writer;
  writer.setStringField("name", "O'Reilly\\test");
  // Values are stored raw — escaping is done by sqlpp11 at execute() time
  EXPECT_EQ(getField<std::string>(writer, "name"), "O'Reilly\\test");
}

// =============================================================================
// Raw JSON field
// =============================================================================

TEST(SqlppRowWriterTest, RawJsonField) {
  SqlppRowWriter writer;
  writer.setRawJsonField("config", R"({"key":"value"})");
  EXPECT_EQ(getField<std::string>(writer, "config"), R"({"key":"value"})");
}

TEST(SqlppRowWriterTest, RawJsonArrayField) {
  SqlppRowWriter writer;
  writer.setRawJsonField("items", R"([1,2,3])");
  EXPECT_EQ(getField<std::string>(writer, "items"), "[1,2,3]");
}

// =============================================================================
// All setXXXField methods return nullopt
// =============================================================================

TEST(SqlppRowWriterTest, AllSetFieldsReturnNullopt) {
  SqlppRowWriter writer;
  EXPECT_EQ(writer.setInt8Field("a", 1), std::nullopt);
  EXPECT_EQ(writer.setInt16Field("b", 2), std::nullopt);
  EXPECT_EQ(writer.setInt32Field("c", 3), std::nullopt);
  EXPECT_EQ(writer.setInt64Field("d", 4), std::nullopt);
  EXPECT_EQ(writer.setUInt8Field("e", 5), std::nullopt);
  EXPECT_EQ(writer.setUInt16Field("f", 6), std::nullopt);
  EXPECT_EQ(writer.setUInt32Field("g", 7), std::nullopt);
  EXPECT_EQ(writer.setUInt64Field("h", 8), std::nullopt);
  EXPECT_EQ(writer.setStringField("i", "x"), std::nullopt);
  EXPECT_EQ(writer.setBoolField("j", true), std::nullopt);
  EXPECT_EQ(writer.setF32Field("k", 1.0f), std::nullopt);
  EXPECT_EQ(writer.setF64Field("l", 2.0), std::nullopt);
  EXPECT_EQ(writer.setRawJsonField("m", "{}"), std::nullopt);
}

// =============================================================================
// Multiple fields accumulation
// =============================================================================

TEST(SqlppRowWriterTest, MultipleFieldsAccumulated) {
  SqlppRowWriter writer;
  writer.setStringField("name", "Alice");
  writer.setInt32Field("age", 30);
  writer.setBoolField("active", true);
  writer.setF64Field("balance", 99.99);

  EXPECT_EQ(writer.size(), 4u);
  EXPECT_FALSE(writer.empty());
  EXPECT_EQ(getField<std::string>(writer, "name"), "Alice");
  EXPECT_EQ(getField<int64_t>(writer, "age"), 30);
  EXPECT_EQ(getField<bool>(writer, "active"), true);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "balance"), 99.99);
}

TEST(SqlppRowWriterTest, FieldOverwrite) {
  SqlppRowWriter writer;
  writer.setInt32Field("val", 1);
  EXPECT_EQ(getField<int64_t>(writer, "val"), 1);
  writer.setInt32Field("val", 2);
  EXPECT_EQ(getField<int64_t>(writer, "val"), 2);
  EXPECT_EQ(writer.size(), 1u); // still just one field
}

// =============================================================================
// Realistic scenario — simulates a validator write() call
// =============================================================================

TEST(SqlppRowWriterTest, RealisticInsertScenario) {
  SqlppRowWriter writer;
  writer.skip({"id", "created_at", "archived_at"});

  // Simulate what CreateBuyInConfigRequestValidator::write() would call:
  writer.setUInt32Field("ancestor_id", 0);
  writer.setInt64Field("money_type_id", 1);
  writer.setInt64Field("currency_id", 3);
  writer.setInt32Field("buy_in", 1000);
  writer.setF64Field("rake", 5.5);
  writer.setInt8Field("re_entry", 1);
  writer.setInt32Field("chips_amount", 5000);

  EXPECT_EQ(writer.size(), 7u);
  EXPECT_FALSE(writer.isUpdate());

  // Verify all fields present with correct types
  EXPECT_EQ(getField<uint64_t>(writer, "ancestor_id"), 0u);
  EXPECT_EQ(getField<int64_t>(writer, "money_type_id"), 1);
  EXPECT_EQ(getField<int64_t>(writer, "currency_id"), 3);
  EXPECT_EQ(getField<int64_t>(writer, "buy_in"), 1000);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rake"), 5.5);
  EXPECT_EQ(getField<int64_t>(writer, "re_entry"), 1);
  EXPECT_EQ(getField<int64_t>(writer, "chips_amount"), 5000);

  // Skipped fields should NOT appear
  EXPECT_EQ(writer.fields().count("id"), 0u);
  EXPECT_EQ(writer.fields().count("created_at"), 0u);
  EXPECT_EQ(writer.fields().count("archived_at"), 0u);
}

TEST(SqlppRowWriterTest, RealisticUpdateScenario) {
  SqlppRowWriter writer(42);
  writer.skip({"id", "created_at"});

  writer.setInt32Field("buy_in", 2000);
  writer.setF64Field("rake", 10.0);

  EXPECT_EQ(writer.size(), 2u);
  EXPECT_TRUE(writer.isUpdate());
  EXPECT_EQ(writer.updateId(), std::optional<uint64_t>{42u});

  EXPECT_EQ(getField<int64_t>(writer, "buy_in"), 2000);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rake"), 10.0);

  EXPECT_EQ(writer.fields().count("id"), 0u);
  EXPECT_EQ(writer.fields().count("created_at"), 0u);
}

// =============================================================================
// Variant type correctness
// =============================================================================

TEST(SqlppRowWriterTest, SignedIntsStoreAsInt64) {
  SqlppRowWriter writer;
  writer.setInt8Field("a", -1);
  writer.setInt16Field("b", -2);
  writer.setInt32Field("c", -3);
  writer.setInt64Field("d", -4);
  for (const auto &[key, val] : writer.fields()) {
    EXPECT_TRUE(std::holds_alternative<int64_t>(val))
        << "field '" << key << "' should be int64_t";
  }
}

TEST(SqlppRowWriterTest, UnsignedIntsStoreAsUInt64) {
  SqlppRowWriter writer;
  writer.setUInt8Field("a", 1);
  writer.setUInt16Field("b", 2);
  writer.setUInt32Field("c", 3);
  writer.setUInt64Field("d", 4);
  for (const auto &[key, val] : writer.fields()) {
    EXPECT_TRUE(std::holds_alternative<uint64_t>(val))
        << "field '" << key << "' should be uint64_t";
  }
}

TEST(SqlppRowWriterTest, FloatsStoreAsDouble) {
  SqlppRowWriter writer;
  writer.setF32Field("a", 1.5f);
  writer.setF64Field("b", 2.5);
  for (const auto &[key, val] : writer.fields()) {
    EXPECT_TRUE(std::holds_alternative<double>(val))
        << "field '" << key << "' should be double";
  }
}

TEST(SqlppRowWriterTest, StringsStoreAsString) {
  SqlppRowWriter writer;
  writer.setStringField("a", "hello");
  writer.setRawJsonField("b", R"({"x":1})");
  for (const auto &[key, val] : writer.fields()) {
    EXPECT_TRUE(std::holds_alternative<std::string>(val))
        << "field '" << key << "' should be std::string";
  }
}

TEST(SqlppRowWriterTest, BoolsStoreAsBool) {
  SqlppRowWriter writer;
  writer.setBoolField("a", true);
  writer.setBoolField("b", false);
  for (const auto &[key, val] : writer.fields()) {
    EXPECT_TRUE(std::holds_alternative<bool>(val))
        << "field '" << key << "' should be bool";
  }
}

// =============================================================================
// Executor / commit() tests
// =============================================================================

TEST(SqlppRowWriterTest, HasExecutorDefaultFalse) {
  SqlppRowWriter writer;
  EXPECT_FALSE(writer.hasExecutor());
}

TEST(SqlppRowWriterTest, SetExecutorMakesHasExecutorTrue) {
  SqlppRowWriter writer;
  writer.setExecutor([](const SqlppRowWriter &) -> int64_t { return 99; });
  EXPECT_TRUE(writer.hasExecutor());
}

TEST(SqlppRowWriterTest, CommitWithoutExecutorReturnsNullopt) {
  SqlppRowWriter writer;
  writer.setInt32Field("x", 1);
  IDataWriter &iWriter = writer;
  EXPECT_EQ(iWriter.commit(), std::nullopt);
}

TEST(SqlppRowWriterTest, CommitWithExecutorCallsIt) {
  SqlppRowWriter writer;
  bool called = false;
  writer.setExecutor([&called](const SqlppRowWriter &w) -> int64_t {
    called = true;
    return static_cast<int64_t>(w.size() * 100);
  });
  writer.setInt32Field("a", 1);
  writer.setStringField("b", "two");
  IDataWriter &iWriter = writer;
  auto result = iWriter.commit();
  EXPECT_TRUE(called);
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 200); // 2 fields * 100
}

TEST(SqlppRowWriterTest, CommitWithExecutorNoFieldsReturnsNullopt) {
  SqlppRowWriter writer;
  writer.setExecutor([](const SqlppRowWriter &) -> int64_t { return 1; });
  IDataWriter &iWriter = writer;
  EXPECT_EQ(iWriter.commit(), std::nullopt);
}

TEST(SqlppRowWriterTest, CommitInsertModePassesCorrectState) {
  SqlppRowWriter writer;
  writer.setExecutor([](const SqlppRowWriter &w) -> int64_t {
    EXPECT_FALSE(w.isUpdate());
    EXPECT_EQ(w.size(), 2u);
    return 42;
  });
  writer.setInt32Field("x", 1);
  writer.setStringField("y", "hello");
  IDataWriter &iWriter = writer;
  auto id = iWriter.commit();
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(*id, 42);
}

TEST(SqlppRowWriterTest, CommitUpdateModePassesCorrectState) {
  SqlppRowWriter writer(77);
  writer.setExecutor([](const SqlppRowWriter &w) -> int64_t {
    EXPECT_TRUE(w.isUpdate());
    EXPECT_EQ(w.updateId(), std::optional<uint64_t>{77u});
    return static_cast<int64_t>(w.updateId().value_or(0));
  });
  writer.setInt32Field("buy_in", 2000);
  IDataWriter &iWriter = writer;
  auto id = iWriter.commit();
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(*id, 77);
}

TEST(SqlppRowWriterTest, CommitRespectsSkippedFields) {
  SqlppRowWriter writer;
  writer.skip({"id", "created_at"});
  writer.setExecutor([](const SqlppRowWriter &w) -> int64_t {
    // Only "name" should be present, not "id" or "created_at"
    EXPECT_EQ(w.fields().count("id"), 0u);
    EXPECT_EQ(w.fields().count("created_at"), 0u);
    EXPECT_EQ(w.fields().count("name"), 1u);
    return 1;
  });
  writer.setUInt64Field("id", 1);
  writer.setStringField("name", "test");
  writer.setInt64Field("created_at", 12345);
  IDataWriter &iWriter = writer;
  auto id = iWriter.commit();
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(*id, 1);
}

TEST(SqlppRowWriterTest, CommitReturnsOptionalInt64) {
  // Verify commit() is accessible via IDataWriter&
  SqlppRowWriter writer;
  writer.setExecutor([](const SqlppRowWriter &) -> int64_t { return 55; });
  writer.setStringField("x", "val");

  IDataWriter &iWriter = writer;
  auto result = iWriter.commit();
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 55);
}
