// Derived types (spec/types): the generated strong types, boxpp's own types
// (boxpp::Uuid, boxpp::Base64, timestamp, ms) and a model that uses them all
// (spec/models/TypedRecord.yaml). Fixtures: core/tests/spec/types/*.yaml.

#include "models/TypedRecordValidator.hpp"
#include "support/NlohmannAccess.hpp"
#include "types/Deadline.hpp"
#include "types/Delta.hpp"
#include "types/Enabled.hpp"
#include "types/Id.hpp"
#include "types/OddDelta.hpp"
#include "types/OrderId.hpp"
#include "types/Percent.hpp"
#include "types/SessionId.hpp"
#include "types/ShortSlug.hpp"
#include "types/TurnTimeout.hpp"
#include "types/UserId.hpp"
#include "types/UserIdHash.hpp"

#include <chrono>
#include <cstdint>
#include <set>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/types/Base64Encoding.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <boxpp/types/UuidHash.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <type_traits>
#include <unordered_set>

using namespace std::chrono_literals;

// =============================================================================
// No conversions — a UserId is not an OrderId, not a uint64_t, not its parent
// =============================================================================

static_assert(!std::is_convertible_v<boxpp::UserId, boxpp::OrderId>);
static_assert(!std::is_convertible_v<boxpp::OrderId, boxpp::UserId>);
static_assert(!std::is_convertible_v<boxpp::UserId, boxpp::Id>);
static_assert(!std::is_convertible_v<boxpp::UserId, uint64_t>);
static_assert(!std::is_constructible_v<boxpp::UserId, uint64_t>); // only via create()
static_assert(!std::is_constructible_v<boxpp::UserId, boxpp::Id>);
static_assert(!std::is_default_constructible_v<boxpp::UserId>); // never an invalid value
static_assert(!std::is_constructible_v<boxpp::Uuid, std::string>);
static_assert(std::is_same_v<boxpp::UserId::value_type, uint64_t>);
static_assert(std::is_same_v<boxpp::Deadline::value_type, std::chrono::system_clock::time_point>);
static_assert(std::is_same_v<boxpp::TurnTimeout::value_type, std::chrono::milliseconds>);
static_assert(std::is_same_v<boxpp::SessionId::value_type, std::string>);

// =============================================================================
// Generated strong types
// =============================================================================

TEST(DerivedTypesTest, IdInheritsMinimum)
{
  const auto [zero, zeroErr] = boxpp::UserId::create(0);
  EXPECT_FALSE(zero.has_value());
  ASSERT_TRUE(zeroErr.has_value());

  const auto [one, oneErr] = boxpp::UserId::create(1);
  ASSERT_TRUE(one.has_value()) << oneErr.value_or("");
  EXPECT_EQ(one->value(), 1u);
}

TEST(DerivedTypesTest, NarrowedMaximum)
{
  EXPECT_TRUE(boxpp::OrderId::create(1000000).ok());
  EXPECT_FALSE(boxpp::OrderId::create(1000001).ok());
  EXPECT_FALSE(boxpp::OrderId::create(0).ok()); // still inherits id's minimum
}

TEST(DerivedTypesTest, PatternsAccumulateAndLengthNarrows)
{
  EXPECT_TRUE(boxpp::ShortSlug::create("abc-1").ok());
  EXPECT_FALSE(boxpp::ShortSlug::create("1abc").ok());      // ShortSlug: must start with a letter
  EXPECT_FALSE(boxpp::ShortSlug::create("ab_c").ok());      // Slug: [a-z0-9-] only
  EXPECT_FALSE(boxpp::ShortSlug::create("abcdefghi").ok()); // maxLength 8 (Slug allows 64)
  EXPECT_FALSE(boxpp::ShortSlug::create("").ok());          // minLength 1 (from Slug)
}

TEST(DerivedTypesTest, FloatRange)
{
  EXPECT_TRUE(boxpp::Percent::create(0.0).ok());
  EXPECT_TRUE(boxpp::Percent::create(100.0).ok());
  EXPECT_FALSE(boxpp::Percent::create(100.5).ok());
  EXPECT_FALSE(boxpp::Percent::create(-1.0).ok());
}

TEST(DerivedTypesTest, ExceptRejectsItsValues)
{
  EXPECT_TRUE(boxpp::Delta::create(-100).ok());
  EXPECT_TRUE(boxpp::Delta::create(1).ok());
  EXPECT_FALSE(boxpp::Delta::create(0).ok()); // except: [0]
  EXPECT_FALSE(boxpp::Delta::create(101).ok());
  // OddDelta: Delta's except plus its own
  EXPECT_FALSE(boxpp::OddDelta::create(0).ok());
  EXPECT_FALSE(boxpp::OddDelta::create(2).ok());
  EXPECT_FALSE(boxpp::OddDelta::create(-2).ok());
  EXPECT_TRUE(boxpp::OddDelta::create(3).ok());
}

TEST(DerivedTypesTest, BoolType)
{
  const auto [on, error] = boxpp::Enabled::create(true);
  ASSERT_TRUE(on.has_value());
  EXPECT_TRUE(on->value());
}

TEST(DerivedTypesTest, DerivedFromUuidKeepsItsPattern)
{
  EXPECT_TRUE(boxpp::SessionId::create("550e8400-e29b-41d4-a716-446655440000").ok());
  EXPECT_FALSE(boxpp::SessionId::create("not-a-uuid").ok());
}

TEST(DerivedTypesTest, DerivedFromMsChecksTheWireValue)
{
  EXPECT_FALSE(boxpp::TurnTimeout::create(999ms).ok());
  const auto [t, error] = boxpp::TurnTimeout::create(1500ms);
  ASSERT_TRUE(t.has_value());
  EXPECT_EQ(t->value(), 1500ms);
}

TEST(DerivedTypesTest, DerivedFromTimestampHoldsATimePoint)
{
  const auto now        = std::chrono::time_point_cast<std::chrono::milliseconds>(std::chrono::system_clock::now());
  const auto [d, error] = boxpp::Deadline::create(now);
  ASSERT_TRUE(d.has_value());
  EXPECT_EQ(d->value(), now);
}

TEST(DerivedTypesTest, ComparisonAndHashWithinOneType)
{
  const auto a = *boxpp::UserId::create(1).value;
  const auto b = *boxpp::UserId::create(2).value;
  EXPECT_TRUE(a == a);
  EXPECT_TRUE(a != b);
  EXPECT_TRUE(a < b);
  const std::unordered_set<boxpp::UserId> set{a, b, a};
  EXPECT_EQ(set.size(), 2u);
  const std::set<boxpp::UserId> ordered{b, a};
  EXPECT_EQ(ordered.begin()->value(), 1u);
}

// =============================================================================
// Numbers have their root primitive's arithmetic; every result is that primitive
// =============================================================================

namespace
{

template<typename A, typename B, typename = void>
struct Adds : std::false_type
{
};

template<typename A, typename B>
struct Adds<A, B, std::void_t<decltype(std::declval<const A&>() + std::declval<const B&>())>> : std::true_type
{
};

template<typename A, typename B, typename = void>
struct Compares : std::false_type
{
};

template<typename A, typename B>
struct Compares<A, B, std::void_t<decltype(std::declval<const A&>() < std::declval<const B&>())>> : std::true_type
{
};

template<typename A, typename B, typename = void>
struct Divides : std::false_type
{
};

template<typename A, typename B>
struct Divides<A, B, std::void_t<decltype(std::declval<const A&>() % std::declval<const B&>())>> : std::true_type
{
};

template<typename T, typename V>
T made(V value)
{
  const auto created = T::create(value);
  EXPECT_TRUE(created.value.has_value()) << created.error.value_or("");
  return created.value.value_or(boxpp::detail::StrongTypeAccess::placeholder<T>());
}

} // namespace

// The results are the root primitive, never the strong type.
static_assert(std::is_same_v<decltype(std::declval<boxpp::Delta>() + std::declval<boxpp::Delta>()), int32_t>);
static_assert(std::is_same_v<decltype(std::declval<boxpp::OddDelta>() - std::declval<boxpp::Delta>()), int32_t>);
static_assert(std::is_same_v<decltype(std::declval<boxpp::Delta>() * 2), int32_t>);
static_assert(std::is_same_v<decltype(-std::declval<boxpp::Delta>()), int32_t>);
static_assert(std::is_same_v<decltype(std::declval<boxpp::Percent>() * 0.5), double>);
static_assert(std::is_same_v<decltype(std::declval<boxpp::UserId>() + 1), uint64_t>);
// One line only: a type meets its ancestors and descendants, never a sibling.
static_assert(Adds<boxpp::UserId, boxpp::Id>::value && Adds<boxpp::Id, boxpp::UserId>::value);
static_assert(!Adds<boxpp::UserId, boxpp::OrderId>::value);
static_assert(!Compares<boxpp::UserId, boxpp::OrderId>::value);
static_assert(!Adds<boxpp::Delta, boxpp::Percent>::value);
// A float never goes into an integer, a bool is not a number, and % needs an integer root.
static_assert(!Adds<boxpp::Delta, double>::value);
static_assert(!Adds<boxpp::Delta, bool>::value);
static_assert(Divides<boxpp::Delta, int32_t>::value);
static_assert(!Divides<boxpp::Percent, double>::value);
// Text and representations have no arithmetic.
static_assert(!Adds<boxpp::SessionId, boxpp::SessionId>::value);
static_assert(!Adds<boxpp::TurnTimeout, boxpp::TurnTimeout>::value);
// Still no conversion: arithmetic is the only way to a number, create() the only way back.
static_assert(!std::is_convertible_v<boxpp::Delta, int32_t>);

TEST(DerivedTypesTest, NumbersComputeLikeTheirRoot)
{
  const auto five  = made<boxpp::Delta>(5);
  const auto three = made<boxpp::OddDelta>(3);
  EXPECT_EQ(five + three, 8);
  EXPECT_EQ(three - five, -2);
  EXPECT_EQ(five * three, 15);
  EXPECT_EQ(five / 2, 2);
  EXPECT_EQ(five % three, 2);
  EXPECT_EQ(-five, -5);
  EXPECT_EQ(+five, 5);
  EXPECT_EQ(10 - five, 5);
  EXPECT_DOUBLE_EQ(made<boxpp::Percent>(50.0) * 0.5, 25.0);
}

TEST(DerivedTypesTest, NumbersCompareAcrossTheirLine)
{
  const auto five  = made<boxpp::Delta>(5);
  const auto three = made<boxpp::OddDelta>(3);
  EXPECT_TRUE(three < five);
  EXPECT_TRUE(five > three);
  EXPECT_TRUE(three <= three);
  EXPECT_TRUE(five >= 5);
  EXPECT_TRUE(five == 5);
  EXPECT_TRUE(5 == five);
  EXPECT_TRUE(three != five);
  EXPECT_TRUE(made<boxpp::UserId>(7) == made<boxpp::Id>(7));
}

TEST(DerivedTypesTest, AResultIsTypedAgainOnlyThroughCreate)
{
  const auto three = made<boxpp::OddDelta>(3);
  // 3 - 5 is -2, which OddDelta excludes: the result is a number, and create() checks it.
  EXPECT_FALSE(boxpp::OddDelta::create(three - made<boxpp::Delta>(5)).ok());
  const auto next = boxpp::OddDelta::create(three + 4);
  ASSERT_TRUE(next.value.has_value());
  EXPECT_EQ(next.value->value(), 7);
}

// =============================================================================
// boxpp::Uuid
// =============================================================================

TEST(BoxppUuidTest, CreateValidatesTheForm)
{
  EXPECT_TRUE(boxpp::Uuid::create("550e8400-e29b-41d4-a716-446655440000").ok());
  EXPECT_TRUE(boxpp::Uuid::create("550E8400-E29B-41D4-A716-446655440000").ok());
  EXPECT_FALSE(boxpp::Uuid::create("550e8400e29b41d4a716446655440000").ok());
  EXPECT_FALSE(boxpp::Uuid::create("{550e8400-e29b-41d4-a716-446655440000}").ok());
  EXPECT_FALSE(boxpp::Uuid::create("550e8400-e29b-41d4-a716-44665544000g").ok());
  EXPECT_FALSE(boxpp::Uuid::create("").ok());
}

TEST(BoxppUuidTest, GenerateMakesVersion4Uuids)
{
  std::unordered_set<boxpp::Uuid> seen;
  for (std::int32_t i = 0; i < 1000; ++i)
  {
    const auto u = boxpp::generateUuid();
    ASSERT_TRUE(boxpp::Uuid::create(u.value()).ok()) << u.value();
    EXPECT_EQ(boxpp::charAt(u.value(), 14), '4') << u.value();                                         // version
    EXPECT_NE(std::string("89ab").find(boxpp::charAt(u.value(), 19)), std::string::npos) << u.value(); // variant
    seen.insert(u);
  }

  EXPECT_EQ(seen.size(), 1000u);
}

// =============================================================================
// boxpp::Base64
// =============================================================================

TEST(BoxppBase64Test, EncodeDecodeRoundTrip)
{
  for (const std::string& bytes : {std::string(""),
                                   std::string("f"),
                                   std::string("fo"),
                                   std::string("foo"),
                                   std::string("foob"),
                                   std::string("fooba"),
                                   std::string("foobar"),
                                   std::string("\x00\xff\x10", 3)})
  {
    const auto b64 = boxpp::encodeBase64(bytes);
    EXPECT_TRUE(boxpp::Base64::create(b64.value()).ok()) << b64.value();
    const auto decoded = boxpp::decodeBase64(b64);
    EXPECT_EQ(std::string(decoded.begin(), decoded.end()), bytes);
  }

  EXPECT_EQ(boxpp::encodeBase64(std::string("foobar")).value(), "Zm9vYmFy");
  EXPECT_EQ(boxpp::encodeBase64(std::string("fo")).value(), "Zm8=");
}

TEST(BoxppBase64Test, CreateValidatesTheText)
{
  EXPECT_TRUE(boxpp::Base64::create("").ok());
  EXPECT_TRUE(boxpp::Base64::create("Zm8=").ok());
  EXPECT_FALSE(boxpp::Base64::create("Zm8").ok());  // length not a multiple of 4
  EXPECT_FALSE(boxpp::Base64::create("Z===").ok()); // too much padding
  EXPECT_FALSE(boxpp::Base64::create("Zm9v!mFy").ok());
  EXPECT_FALSE(boxpp::Base64::create("Zm=v").ok()); // padding in the middle
}

// =============================================================================
// A model with derived-type fields
// =============================================================================

namespace
{

nlohmann::json validRecordJson()
{
  return nlohmann::json{
    {"user_id", 7},
    {"order_id", 99},
    {"session", "550e8400-e29b-41d4-a716-446655440000"},
    {"request_id", "123e4567-e89b-42d3-a456-426614174000"},
    {"avatar", "Zm9vYmFy"},
    {"slug", "abc"},
    {"share", 25.5},
    {"enabled", true},
    {"deadline", 1700000000000},
    {"created_at", 1600000000123},
    {"timeout", 2000},
    {"delay", 0},
    {"friends", {1, 2, 3}},
  };
}

boxpp::CreateResult<TypedRecord> fromJson(const nlohmann::json& j)
{
  return TypedRecordValidator::create<boxpp::NlohmannJsonReader>(j.dump());
}

} // namespace

TEST(TypedRecordTest, ReadsStrongTypesFromJson)
{
  const auto [rec, error] = fromJson(validRecordJson());
  ASSERT_TRUE(rec) << error.value_or("");

  static_assert(std::is_same_v<std::decay_t<decltype(rec->user_id())>, boxpp::UserId>);
  static_assert(std::is_same_v<std::decay_t<decltype(rec->request_id())>, boxpp::Uuid>);
  static_assert(std::is_same_v<std::decay_t<decltype(rec->created_at())>, std::chrono::system_clock::time_point>);

  EXPECT_EQ(rec->user_id().value(), 7u);
  ASSERT_TRUE(rec->order_id().has_value());
  EXPECT_EQ(rec->order_id()->value(), 99u);
  EXPECT_EQ(rec->session().value(), "550e8400-e29b-41d4-a716-446655440000");
  EXPECT_EQ(rec->request_id().value(), "123e4567-e89b-42d3-a456-426614174000");
  ASSERT_TRUE(rec->avatar().has_value());
  const auto bytes = boxpp::decodeBase64(*rec->avatar());
  EXPECT_EQ(std::string(bytes.begin(), bytes.end()), "foobar");
  EXPECT_EQ(rec->slug().value(), "abc");
  EXPECT_DOUBLE_EQ(rec->share().value(), 25.5);
  EXPECT_TRUE(rec->enabled().value());
  EXPECT_EQ(rec->deadline().value().time_since_epoch(), std::chrono::milliseconds(1700000000000));
  EXPECT_EQ(rec->created_at().time_since_epoch(), std::chrono::milliseconds(1600000000123));
  EXPECT_EQ(rec->timeout().value(), 2000ms);
  ASSERT_TRUE(rec->delay().has_value());
  EXPECT_EQ(*rec->delay(), 0ms);
  ASSERT_EQ(rec->friends().size(), 3u);
  const auto* const third = boxpp::elementAt(rec->friends(), 2);
  ASSERT_NE(third, nullptr);
  EXPECT_EQ(third->value(), 3u);
}

TEST(TypedRecordTest, WritesWireValues)
{
  const auto [rec, err] = fromJson(validRecordJson());
  ASSERT_TRUE(rec) << err.value_or("");

  const auto written = TypedRecordValidator::write<nlohmann::json>(*rec, "application/json");
  ASSERT_FALSE(written.error.has_value()) << *written.error;
  ASSERT_TRUE(written.data.has_value());
  const auto& j = *written.data;
  EXPECT_EQ(boxpp::test::memberOf(j, "user_id"), 7);
  EXPECT_EQ(boxpp::test::memberOf(j, "request_id"), "123e4567-e89b-42d3-a456-426614174000");
  EXPECT_EQ(boxpp::test::memberOf(j, "avatar"), "Zm9vYmFy");
  EXPECT_EQ(boxpp::test::memberOf(j, "created_at"), 1600000000123);
  EXPECT_EQ(boxpp::test::memberOf(j, "deadline"), 1700000000000);
  EXPECT_EQ(boxpp::test::memberOf(j, "timeout"), 2000);
  EXPECT_EQ(boxpp::test::memberOf(j, "friends"), nlohmann::json({1, 2, 3}));

  // and it reads back into an equal model
  const auto [again, againErr] = fromJson(j);
  ASSERT_TRUE(again) << againErr.value_or("");
  EXPECT_EQ(again->user_id(), rec->user_id());
  EXPECT_EQ(again->created_at(), rec->created_at());
}

TEST(TypedRecordTest, RejectsValuesOutsideTheirTypes)
{
  struct Case
  {
    const char* field;
    nlohmann::json value;
  };

  for (const auto& c : {Case{"user_id", 0},         // id: minimum 1
                        Case{"order_id", 2000000},  // OrderId: maximum 1000000
                        Case{"session", "nope"},    // uuid pattern
                        Case{"request_id", "nope"}, // boxpp uuid
                        Case{"avatar", "Zm8"},      // base64
                        Case{"slug", "1abc"},       // ShortSlug pattern
                        Case{"share", 75.0},        // field narrows Percent to 50
                        Case{"timeout", 10},        // TurnTimeout: minimum 1000
                        Case{"delay", -1},          // field minimum 0
                        Case{"friends", {1, 0}}})   // element: UserId minimum 1
  {
    auto j = validRecordJson();
    boxpp::test::setMember(j, c.field, c.value);
    const auto [rec, error] = fromJson(j);
    EXPECT_FALSE(rec) << c.field << " = " << c.value.dump() << " was accepted";
    ASSERT_TRUE(error.has_value()) << c.field;
    EXPECT_NE(error->find(c.field), std::string::npos) << *error;
  }
}

TEST(TypedRecordTest, CreateFromMemoryTakesStrongTypesAndChecksFieldNarrowing)
{
  const auto make = [](double share)
  {
    return TypedRecordValidator::create(*boxpp::UserId::create(1).value,
                                        std::nullopt,
                                        *boxpp::SessionId::create("550e8400-e29b-41d4-a716-446655440000").value,
                                        boxpp::generateUuid(),
                                        boxpp::encodeBase64(std::string("hi")),
                                        *boxpp::ShortSlug::create("ok").value,
                                        *boxpp::Percent::create(share).value,
                                        *boxpp::Enabled::create(false).value,
                                        *boxpp::Deadline::create(std::chrono::system_clock::time_point{}).value,
                                        std::chrono::system_clock::time_point{},
                                        *boxpp::TurnTimeout::create(1000ms).value,
                                        std::nullopt,
                                        std::vector<boxpp::UserId>{*boxpp::UserId::create(5).value});
  };

  const auto [ok, okErr] = make(50.0);
  EXPECT_TRUE(ok) << okErr.value_or("");

  // 75 is a valid Percent but the field narrows it to at most 50
  const auto [bad, badErr] = make(75.0);
  EXPECT_FALSE(bad);
  ASSERT_TRUE(badErr.has_value());
  EXPECT_NE(badErr->find("share"), std::string::npos) << *badErr;
}
