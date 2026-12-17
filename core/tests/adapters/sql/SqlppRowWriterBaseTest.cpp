
#include <cstdint>
#include <limits>
#include <string>

#include <boxpp/adapters/sql/MysqlSqlppRowWriter.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowWriter.hpp>
#include <gtest/gtest.h>

using namespace boxpp;
using FieldValue = detail::SqlppRowWriterBase::FieldValue;

// Database-agnostic behaviour of the sqlpp11 row writers (field collection,
// skip(), executor), run against both MysqlSqlppRowWriter and
// PostgresSqlppRowWriter. SQL generation against a real server is covered by
// the *_integration tests in adapters/mysql/ and adapters/postgres/.
template<typename Writer>
class SqlppRowWriterBaseTest : public ::testing::Test
{
};

// Both databases' SqlppRowWriter: the MySQL and the PostgreSQL one.
using RowWriterTypes = ::testing::Types<boxpp::MysqlSqlppRowWriter, boxpp::PostgresSqlppRowWriter>;

TYPED_TEST_SUITE(SqlppRowWriterBaseTest, RowWriterTypes);

// =============================================================================
// Helper — extract typed value from the variant
// =============================================================================

// The field's value as a T; a missing field or another type fails the test and gives T{}.
template<typename T>
T getField(const detail::SqlppRowWriterBase& w, const std::string& name)
{
  const auto it = w.fields().find(name);
  if (it == w.fields().end())
  {
    ADD_FAILURE() << "field not found: " << name;
    return T{};
  }

  const T* const value = std::get_if<T>(&it->second);
  if (value == nullptr)
  {
    ADD_FAILURE() << "field " << name << " holds another type";
    return T{};
  }

  return *value;
}

// =============================================================================
// Construction tests
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, DefaultConstructIsInsertMode)
{
  const TypeParam writer{};
  EXPECT_FALSE(writer.isUpdate());
  EXPECT_TRUE(writer.empty());
  EXPECT_EQ(writer.size(), 0u);
}

TYPED_TEST(SqlppRowWriterBaseTest, IdConstructIsUpdateMode)
{
  const TypeParam writer(42);
  EXPECT_TRUE(writer.isUpdate());
  EXPECT_EQ(writer.updateId(), std::optional<uint64_t>{42u});
  EXPECT_TRUE(writer.empty());
}

TYPED_TEST(SqlppRowWriterBaseTest, UpdateIdReturnsNulloptInInsertMode)
{
  const TypeParam writer{};
  EXPECT_FALSE(writer.updateId().has_value());
}

// =============================================================================
// getMimeType
// =============================================================================

// =============================================================================
// skip() tests
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, SkipExcludesFields)
{
  TypeParam writer;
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

TYPED_TEST(SqlppRowWriterBaseTest, SkipDoesNotAffectNonSkippedFields)
{
  TypeParam writer;
  writer.skip({"x"});
  writer.setInt32Field("a", 1);
  writer.setInt32Field("x", 99);
  writer.setInt32Field("b", 2);
  EXPECT_EQ(writer.size(), 2u);
  EXPECT_EQ(writer.fields().count("x"), 0u);
  EXPECT_EQ(getField<int64_t>(writer, "a"), 1);
  EXPECT_EQ(getField<int64_t>(writer, "b"), 2);
}

TYPED_TEST(SqlppRowWriterBaseTest, SkipStringField)
{
  TypeParam writer;
  writer.skip({"secret"});
  writer.setStringField("secret", "password");
  writer.setStringField("name", "visible");
  EXPECT_EQ(writer.size(), 1u);
  EXPECT_EQ(writer.fields().count("secret"), 0u);
  EXPECT_EQ(getField<std::string>(writer, "name"), "visible");
}

TYPED_TEST(SqlppRowWriterBaseTest, SkipRawJsonField)
{
  TypeParam writer;
  writer.skip({"metadata"});
  writer.setRawJsonField("metadata", R"({"key":"val"})");
  writer.setInt32Field("id_val", 1);
  EXPECT_EQ(writer.size(), 1u);
  EXPECT_EQ(writer.fields().count("metadata"), 0u);
}

TYPED_TEST(SqlppRowWriterBaseTest, SkipBoolField)
{
  TypeParam writer;
  writer.skip({"flag"});
  writer.setBoolField("flag", true);
  writer.setInt32Field("x", 1);
  EXPECT_EQ(writer.size(), 1u);
  EXPECT_EQ(writer.fields().count("flag"), 0u);
}

TYPED_TEST(SqlppRowWriterBaseTest, SkipFloatField)
{
  TypeParam writer;
  writer.skip({"rate"});
  writer.setF64Field("rate", 3.14);
  writer.setInt32Field("x", 1);
  EXPECT_EQ(writer.size(), 1u);
  EXPECT_EQ(writer.fields().count("rate"), 0u);
}

// =============================================================================
// Integer fields — all widths stored correctly
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, Int8Field)
{
  TypeParam writer;
  writer.setInt8Field("val", -42);
  EXPECT_EQ(getField<int64_t>(writer, "val"), -42);
}

TYPED_TEST(SqlppRowWriterBaseTest, Int16Field)
{
  TypeParam writer;
  writer.setInt16Field("val", -1000);
  EXPECT_EQ(getField<int64_t>(writer, "val"), -1000);
}

TYPED_TEST(SqlppRowWriterBaseTest, Int32Field)
{
  TypeParam writer;
  writer.setInt32Field("val", 2147483647);
  EXPECT_EQ(getField<int64_t>(writer, "val"), 2147483647);
}

TYPED_TEST(SqlppRowWriterBaseTest, Int64Field)
{
  TypeParam writer;
  writer.setInt64Field("val", INT64_MAX);
  EXPECT_EQ(getField<int64_t>(writer, "val"), INT64_MAX);
}

TYPED_TEST(SqlppRowWriterBaseTest, UInt8Field)
{
  TypeParam writer;
  writer.setUInt8Field("val", 255);
  EXPECT_EQ(getField<uint64_t>(writer, "val"), 255u);
}

TYPED_TEST(SqlppRowWriterBaseTest, UInt16Field)
{
  TypeParam writer;
  writer.setUInt16Field("val", 65535);
  EXPECT_EQ(getField<uint64_t>(writer, "val"), 65535u);
}

TYPED_TEST(SqlppRowWriterBaseTest, UInt32Field)
{
  TypeParam writer;
  writer.setUInt32Field("val", 4294967295u);
  EXPECT_EQ(getField<uint64_t>(writer, "val"), 4294967295u);
}

TYPED_TEST(SqlppRowWriterBaseTest, UInt64Field)
{
  TypeParam writer;
  writer.setUInt64Field("val", UINT64_MAX);
  EXPECT_EQ(getField<uint64_t>(writer, "val"), UINT64_MAX);
}

// =============================================================================
// Bool fields
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, BoolTrue)
{
  TypeParam writer;
  writer.setBoolField("active", true);
  EXPECT_EQ(getField<bool>(writer, "active"), true);
}

TYPED_TEST(SqlppRowWriterBaseTest, BoolFalse)
{
  TypeParam writer;
  writer.setBoolField("active", false);
  EXPECT_EQ(getField<bool>(writer, "active"), false);
}

// =============================================================================
// Floating-point fields
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, F32Field)
{
  TypeParam writer;
  writer.setF32Field("rate", 5.5f);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rate"), 5.5);
}

TYPED_TEST(SqlppRowWriterBaseTest, F64Field)
{
  TypeParam writer;
  writer.setF64Field("rate", 3.14);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rate"), 3.14);
}

TYPED_TEST(SqlppRowWriterBaseTest, F64Zero)
{
  TypeParam writer;
  writer.setF64Field("rate", 0.0);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rate"), 0.0);
}

TYPED_TEST(SqlppRowWriterBaseTest, F64Negative)
{
  TypeParam writer;
  writer.setF64Field("rate", -9.99);
  EXPECT_DOUBLE_EQ(getField<double>(writer, "rate"), -9.99);
}

// =============================================================================
// String fields
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, StringField)
{
  TypeParam writer;
  writer.setStringField("name", "Alice");
  EXPECT_EQ(getField<std::string>(writer, "name"), "Alice");
}

TYPED_TEST(SqlppRowWriterBaseTest, EmptyString)
{
  TypeParam writer;
  writer.setStringField("name", "");
  EXPECT_EQ(getField<std::string>(writer, "name"), "");
}

TYPED_TEST(SqlppRowWriterBaseTest, StringWithSpecialChars)
{
  TypeParam writer;
  writer.setStringField("name", "O'Reilly\\test");
  // Values are stored raw — escaping is done by sqlpp11 at execute() time
  EXPECT_EQ(getField<std::string>(writer, "name"), "O'Reilly\\test");
}

// =============================================================================
// Raw JSON field
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, RawJsonField)
{
  TypeParam writer;
  writer.setRawJsonField("config", R"({"key":"value"})");
  EXPECT_EQ(getField<std::string>(writer, "config"), R"({"key":"value"})");
}

TYPED_TEST(SqlppRowWriterBaseTest, RawJsonArrayField)
{
  TypeParam writer;
  writer.setRawJsonField("items", R"([1,2,3])");
  EXPECT_EQ(getField<std::string>(writer, "items"), "[1,2,3]");
}

// =============================================================================
// All setXXXField methods return nullopt
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, AllSetFieldsReturnNullopt)
{
  TypeParam writer;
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

TYPED_TEST(SqlppRowWriterBaseTest, MultipleFieldsAccumulated)
{
  TypeParam writer;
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

TYPED_TEST(SqlppRowWriterBaseTest, FieldOverwrite)
{
  TypeParam writer;
  writer.setInt32Field("val", 1);
  EXPECT_EQ(getField<int64_t>(writer, "val"), 1);
  writer.setInt32Field("val", 2);
  EXPECT_EQ(getField<int64_t>(writer, "val"), 2);
  EXPECT_EQ(writer.size(), 1u); // still just one field
}

// =============================================================================
// Realistic scenario — simulates a validator write() call
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, RealisticInsertScenario)
{
  TypeParam writer;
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

TYPED_TEST(SqlppRowWriterBaseTest, RealisticUpdateScenario)
{
  TypeParam writer(42);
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

TYPED_TEST(SqlppRowWriterBaseTest, SignedIntsStoreAsInt64)
{
  TypeParam writer;
  writer.setInt8Field("a", -1);
  writer.setInt16Field("b", -2);
  writer.setInt32Field("c", -3);
  writer.setInt64Field("d", -4);
  for (const auto& [key, val] : writer.fields())
  {
    EXPECT_TRUE(std::holds_alternative<int64_t>(val)) << "field '" << key << "' should be int64_t";
  }
}

TYPED_TEST(SqlppRowWriterBaseTest, UnsignedIntsStoreAsUInt64)
{
  TypeParam writer;
  writer.setUInt8Field("a", 1);
  writer.setUInt16Field("b", 2);
  writer.setUInt32Field("c", 3);
  writer.setUInt64Field("d", 4);
  for (const auto& [key, val] : writer.fields())
  {
    EXPECT_TRUE(std::holds_alternative<uint64_t>(val)) << "field '" << key << "' should be uint64_t";
  }
}

TYPED_TEST(SqlppRowWriterBaseTest, FloatsStoreAsDouble)
{
  TypeParam writer;
  writer.setF32Field("a", 1.5f);
  writer.setF64Field("b", 2.5);
  for (const auto& [key, val] : writer.fields())
  {
    EXPECT_TRUE(std::holds_alternative<double>(val)) << "field '" << key << "' should be double";
  }
}

TYPED_TEST(SqlppRowWriterBaseTest, StringsStoreAsString)
{
  TypeParam writer;
  writer.setStringField("a", "hello");
  writer.setRawJsonField("b", R"({"x":1})");
  for (const auto& [key, val] : writer.fields())
  {
    EXPECT_TRUE(std::holds_alternative<std::string>(val)) << "field '" << key << "' should be std::string";
  }
}

TYPED_TEST(SqlppRowWriterBaseTest, BoolsStoreAsBool)
{
  TypeParam writer;
  writer.setBoolField("a", true);
  writer.setBoolField("b", false);
  for (const auto& [key, val] : writer.fields())
  {
    EXPECT_TRUE(std::holds_alternative<bool>(val)) << "field '" << key << "' should be bool";
  }
}

// =============================================================================
// Executor / commit() tests
// =============================================================================

TYPED_TEST(SqlppRowWriterBaseTest, HasExecutorDefaultFalse)
{
  const TypeParam writer{};
  EXPECT_FALSE(writer.hasExecutor());
}

TYPED_TEST(SqlppRowWriterBaseTest, SetExecutorMakesHasExecutorTrue)
{
  TypeParam writer;
  writer.setExecutor(
    [](const detail::SqlppRowWriterBase&) -> CommitResult
    {
      return CommitResult{99, std::nullopt};
    });

  EXPECT_TRUE(writer.hasExecutor());
}

TYPED_TEST(SqlppRowWriterBaseTest, CommitWithoutExecutorReturnsNullopt)
{
  TypeParam writer;
  writer.setInt32Field("x", 1);
  DataWriter& iWriter = writer;
  EXPECT_EQ(iWriter.commit().id, std::nullopt);
}

TYPED_TEST(SqlppRowWriterBaseTest, CommitWithExecutorCallsIt)
{
  TypeParam writer;
  bool called = false;
  writer.setExecutor(
    [&called](const detail::SqlppRowWriterBase& w) -> CommitResult
    {
      called = true;
      return CommitResult{static_cast<int64_t>(w.size() * 100), std::nullopt};
    });

  writer.setInt32Field("a", 1);
  writer.setStringField("b", "two");
  DataWriter& iWriter              = writer;
  const boxpp::CommitResult result = iWriter.commit();
  EXPECT_TRUE(called);
  ASSERT_TRUE(result.id.has_value());
  EXPECT_EQ(*result.id, 200); // 2 fields * 100
}

TYPED_TEST(SqlppRowWriterBaseTest, CommitWithExecutorNoFieldsReturnsNullopt)
{
  TypeParam writer;
  writer.setExecutor(
    [](const detail::SqlppRowWriterBase&) -> CommitResult
    {
      return CommitResult{1, std::nullopt};
    });

  DataWriter& iWriter = writer;
  EXPECT_EQ(iWriter.commit().id, std::nullopt);
}

TYPED_TEST(SqlppRowWriterBaseTest, CommitInsertModePassesCorrectState)
{
  TypeParam writer;
  writer.setExecutor(
    [](const detail::SqlppRowWriterBase& w) -> CommitResult
    {
      EXPECT_FALSE(w.isUpdate());
      EXPECT_EQ(w.size(), 2u);
      return CommitResult{42, std::nullopt};
    });

  writer.setInt32Field("x", 1);
  writer.setStringField("y", "hello");
  DataWriter& iWriter          = writer;
  const boxpp::CommitResult id = iWriter.commit();
  ASSERT_TRUE(id.id.has_value());
  EXPECT_EQ(*id.id, 42);
}

TYPED_TEST(SqlppRowWriterBaseTest, CommitUpdateModePassesCorrectState)
{
  TypeParam writer(77);
  writer.setExecutor(
    [](const detail::SqlppRowWriterBase& w) -> CommitResult
    {
      EXPECT_TRUE(w.isUpdate());
      EXPECT_EQ(w.updateId(), std::optional<uint64_t>{77u});
      return CommitResult{static_cast<int64_t>(w.updateId().value_or(0)), std::nullopt};
    });

  writer.setInt32Field("buy_in", 2000);
  DataWriter& iWriter          = writer;
  const boxpp::CommitResult id = iWriter.commit();
  ASSERT_TRUE(id.id.has_value());
  EXPECT_EQ(*id.id, 77);
}

TYPED_TEST(SqlppRowWriterBaseTest, CommitRespectsSkippedFields)
{
  TypeParam writer;
  writer.skip({"id", "created_at"});
  writer.setExecutor(
    [](const detail::SqlppRowWriterBase& w) -> CommitResult
    {
      // Only "name" should be present, not "id" or "created_at"
      EXPECT_EQ(w.fields().count("id"), 0u);
      EXPECT_EQ(w.fields().count("created_at"), 0u);
      EXPECT_EQ(w.fields().count("name"), 1u);
      return CommitResult{1, std::nullopt};
    });

  writer.setUInt64Field("id", 1);
  writer.setStringField("name", "test");
  writer.setInt64Field("created_at", 12345);
  DataWriter& iWriter          = writer;
  const boxpp::CommitResult id = iWriter.commit();
  ASSERT_TRUE(id.id.has_value());
  EXPECT_EQ(*id.id, 1);
}

TYPED_TEST(SqlppRowWriterBaseTest, CommitReturnsOptionalInt64)
{
  // Verify commit() is accessible via DataWriter&
  TypeParam writer;
  writer.setExecutor(
    [](const detail::SqlppRowWriterBase&) -> CommitResult
    {
      return CommitResult{55, std::nullopt};
    });

  writer.setStringField("x", "val");

  DataWriter& iWriter              = writer;
  const boxpp::CommitResult result = iWriter.commit();
  ASSERT_TRUE(result.id.has_value());
  EXPECT_EQ(*result.id, 55);
}
