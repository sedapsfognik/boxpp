#include "generated/enums/GameType.hpp"

#include "generated/enums/GameTypeConversions.hpp"
#include "generated/enums/GameTypeGroups.hpp"

#include <array>

#include <gtest/gtest.h>

using namespace boxpp;

// ─────────────────────────────────────────────────────────────────────────────
// Basic conversions
// ─────────────────────────────────────────────────────────────────────────────

TEST(GameTypeTest, ToStringAllValues)
{
  EXPECT_EQ(toString(GameType::Invalid), "Invalid");
  EXPECT_EQ(toString(GameType::NlhCash), "NlhCash");
  EXPECT_EQ(toString(GameType::PloCash), "PloCash");
  EXPECT_EQ(toString(GameType::NlhSng), "NlhSng");
  EXPECT_EQ(toString(GameType::PloSng), "PloSng");
  EXPECT_EQ(toString(GameType::NlhMtt), "NlhMtt");
  EXPECT_EQ(toString(GameType::PloMtt), "PloMtt");
  EXPECT_EQ(toString(GameType::NlhSpin), "NlhSpin");
  EXPECT_EQ(toString(GameType::PloSpin), "PloSpin");
  EXPECT_EQ(toString(GameType::NlhSpinHeadsUp), "NlhSpinHeadsUp");
  EXPECT_EQ(toString(GameType::PloSpinHeadsUp), "PloSpinHeadsUp");
  EXPECT_EQ(toString(GameType::NlhMttKnockout), "NlhMttKnockout");
  EXPECT_EQ(toString(GameType::PloMttKnockout), "PloMttKnockout");
}

TEST(GameTypeTest, ToStringUnknownValueReturnsNullopt)
{
  EXPECT_FALSE(toString(static_cast<GameType>(99)).has_value());
}

TEST(GameTypeTest, FromIntAllValues)
{
  EXPECT_EQ(fromInt<GameType>(0), GameType::Invalid);
  EXPECT_EQ(fromInt<GameType>(1), GameType::NlhCash);
  EXPECT_EQ(fromInt<GameType>(2), GameType::PloCash);
  EXPECT_EQ(fromInt<GameType>(3), GameType::NlhSng);
  EXPECT_EQ(fromInt<GameType>(4), GameType::PloSng);
  EXPECT_EQ(fromInt<GameType>(5), GameType::NlhMtt);
  EXPECT_EQ(fromInt<GameType>(6), GameType::PloMtt);
  EXPECT_EQ(fromInt<GameType>(7), GameType::NlhSpin);
  EXPECT_EQ(fromInt<GameType>(8), GameType::PloSpin);
  EXPECT_EQ(fromInt<GameType>(9), GameType::NlhSpinHeadsUp);
  EXPECT_EQ(fromInt<GameType>(10), GameType::PloSpinHeadsUp);
  EXPECT_EQ(fromInt<GameType>(11), GameType::NlhMttKnockout);
  EXPECT_EQ(fromInt<GameType>(12), GameType::PloMttKnockout);
}

TEST(GameTypeTest, FromIntUnknownValueReturnsNullopt)
{
  EXPECT_FALSE(fromInt<GameType>(99).has_value());
  EXPECT_FALSE(fromInt<GameType>(13).has_value());
}

TEST(GameTypeTest, FromStringRoundTrip)
{
  const std::array all{
    GameType::Invalid,
    GameType::NlhCash,
    GameType::PloCash,
    GameType::NlhSng,
    GameType::PloSng,
    GameType::NlhMtt,
    GameType::PloMtt,
    GameType::NlhSpin,
    GameType::PloSpin,
    GameType::NlhSpinHeadsUp,
    GameType::PloSpinHeadsUp,
    GameType::NlhMttKnockout,
    GameType::PloMttKnockout,
  };

  for (const auto v : all)
  {
    const auto s = toString(v);
    ASSERT_TRUE(s.has_value());
    const auto back = fromString<GameType>(*s);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(*back, v);
  }
}

// ─────────────────────────────────────────────────────────────────────────────
// isTournamentGameType — the primary case under investigation:
//   NlhMtt has value 5 and must be recognised as a tournament type.
// ─────────────────────────────────────────────────────────────────────────────

TEST(GameTypeTest, IsTournamentGameType_NlhMttIsId5)
{
  // Regression: numeric ID 5 (NlhMtt) must be a tournament type.
  // This is the exact check that was firing "player pool is not a tournament"
  // in TournamentTools when passed gameTypeId == 5.
  EXPECT_TRUE(isTournamentGameType(5));
  EXPECT_TRUE(isTournamentGameType(int32_t{5}));
  EXPECT_TRUE(isTournamentGameType(int64_t{5}));
  EXPECT_TRUE(isTournamentGameType(uint32_t{5}));
  EXPECT_TRUE(isTournamentGameType(static_cast<uint8_t>(5)));
  EXPECT_TRUE(isTournamentGameType(GameType::NlhMtt));
  ASSERT_EQ(fromInt<GameType>(5), GameType::NlhMtt);
}

TEST(GameTypeTest, IsTournamentGameType_AllTournamentTypes)
{
  const std::array tournaments{
    GameType::NlhSng,
    GameType::PloSng,
    GameType::NlhMtt,
    GameType::PloMtt,
    GameType::NlhSpin,
    GameType::PloSpin,
    GameType::NlhSpinHeadsUp,
    GameType::PloSpinHeadsUp,
    GameType::NlhMttKnockout,
    GameType::PloMttKnockout,
  };

  for (const auto v : tournaments)
  {
    EXPECT_TRUE(isTournamentGameType(v)) << "Expected tournament: " << toString(v).value_or("?");
    // Also verify the integral overload works identically
    EXPECT_TRUE(isTournamentGameType(static_cast<uint8_t>(toInt(v)))) << "Expected tournament via int: " << toString(v).value_or("?");
  }
}

TEST(GameTypeTest, IsTournamentGameType_NonTournamentTypes)
{
  const std::array nonTournaments{
    GameType::Invalid,
    GameType::NlhCash,
    GameType::PloCash,
  };

  for (const auto v : nonTournaments)
  {
    EXPECT_FALSE(isTournamentGameType(v)) << "Expected non-tournament: " << toString(v).value_or("?");
    EXPECT_FALSE(isTournamentGameType(static_cast<uint8_t>(toInt(v)))) << "Expected non-tournament via int: " << toString(v).value_or("?");
  }
}

TEST(GameTypeTest, GetTournamentGameTypesSet)
{
  const auto& tournamentGameType = getTournamentGameType();
  // Must contain NlhMtt (5)
  EXPECT_TRUE(tournamentGameType.count(5));
  // Must not contain cash types
  EXPECT_FALSE(tournamentGameType.count(1)); // NlhCash
  EXPECT_FALSE(tournamentGameType.count(2)); // PloCash
  EXPECT_FALSE(tournamentGameType.count(0)); // Invalid
  // Full expected set: 3,4,5,6,7,8,9,10,11,12
  EXPECT_EQ(tournamentGameType.size(), 10u);
}

// ─────────────────────────────────────────────────────────────────────────────
// isMttGameType
// ─────────────────────────────────────────────────────────────────────────────

TEST(GameTypeTest, IsMttGameType)
{
  EXPECT_TRUE(isMttGameType(GameType::NlhMtt));
  EXPECT_TRUE(isMttGameType(GameType::PloMtt));
  EXPECT_TRUE(isMttGameType(GameType::NlhMttKnockout));
  EXPECT_TRUE(isMttGameType(GameType::PloMttKnockout));

  EXPECT_FALSE(isMttGameType(GameType::NlhCash));
  EXPECT_FALSE(isMttGameType(GameType::NlhSng));
  EXPECT_FALSE(isMttGameType(GameType::NlhSpin));
  EXPECT_FALSE(isMttGameType(GameType::Invalid));

  // Integral overload
  EXPECT_TRUE(isMttGameType(static_cast<uint8_t>(5)));  // NlhMtt
  EXPECT_FALSE(isMttGameType(static_cast<uint8_t>(1))); // NlhCash
}

// ─────────────────────────────────────────────────────────────────────────────
// isCashGameType
// ─────────────────────────────────────────────────────────────────────────────

TEST(GameTypeTest, IsCashGameType)
{
  EXPECT_TRUE(isCashGameType(GameType::NlhCash));
  EXPECT_TRUE(isCashGameType(GameType::PloCash));

  EXPECT_FALSE(isCashGameType(GameType::NlhMtt));
  EXPECT_FALSE(isCashGameType(GameType::NlhSng));
  EXPECT_FALSE(isCashGameType(GameType::Invalid));

  EXPECT_TRUE(isCashGameType(static_cast<uint8_t>(1)));  // NlhCash
  EXPECT_FALSE(isCashGameType(static_cast<uint8_t>(5))); // NlhMtt
}

// ─────────────────────────────────────────────────────────────────────────────
// Other classifiers — smoke tests
// ─────────────────────────────────────────────────────────────────────────────

TEST(GameTypeTest, IsSngGameType)
{
  EXPECT_TRUE(isSngGameType(GameType::NlhSng));
  EXPECT_TRUE(isSngGameType(GameType::PloSng));
  EXPECT_FALSE(isSngGameType(GameType::NlhMtt));
  EXPECT_FALSE(isSngGameType(GameType::NlhCash));
}

TEST(GameTypeTest, IsSpinGameType)
{
  EXPECT_TRUE(isSpinGameType(GameType::NlhSpin));
  EXPECT_TRUE(isSpinGameType(GameType::PloSpin));
  EXPECT_TRUE(isSpinGameType(GameType::NlhSpinHeadsUp));
  EXPECT_TRUE(isSpinGameType(GameType::PloSpinHeadsUp));
  EXPECT_FALSE(isSpinGameType(GameType::NlhMtt));
}

TEST(GameTypeTest, IsHeadsUpGameType)
{
  EXPECT_TRUE(isHeadsUpGameType(GameType::NlhSpinHeadsUp));
  EXPECT_TRUE(isHeadsUpGameType(GameType::PloSpinHeadsUp));
  EXPECT_FALSE(isHeadsUpGameType(GameType::NlhSpin));
  EXPECT_FALSE(isHeadsUpGameType(GameType::NlhMtt));
}

TEST(GameTypeTest, IsKnockoutGameType)
{
  EXPECT_TRUE(isKnockoutGameType(GameType::NlhMttKnockout));
  EXPECT_TRUE(isKnockoutGameType(GameType::PloMttKnockout));
  EXPECT_FALSE(isKnockoutGameType(GameType::NlhMtt));
  EXPECT_FALSE(isKnockoutGameType(GameType::NlhSng));
}

TEST(GameTypeTest, IsPloGameType)
{
  EXPECT_TRUE(isPloGameType(GameType::PloCash));
  EXPECT_TRUE(isPloGameType(GameType::PloSng));
  EXPECT_TRUE(isPloGameType(GameType::PloMtt));
  EXPECT_TRUE(isPloGameType(GameType::PloSpin));
  EXPECT_TRUE(isPloGameType(GameType::PloSpinHeadsUp));
  EXPECT_TRUE(isPloGameType(GameType::PloMttKnockout));

  EXPECT_FALSE(isPloGameType(GameType::NlhCash));
  EXPECT_FALSE(isPloGameType(GameType::NlhMtt));
  EXPECT_FALSE(isPloGameType(GameType::Invalid));
}

TEST(GameTypeTest, IsSingleTableTournamentGameType)
{
  EXPECT_TRUE(isSingleTableTournamentGameType(GameType::NlhSng));
  EXPECT_TRUE(isSingleTableTournamentGameType(GameType::PloSng));
  EXPECT_TRUE(isSingleTableTournamentGameType(GameType::NlhSpin));
  EXPECT_TRUE(isSingleTableTournamentGameType(GameType::PloSpin));
  EXPECT_TRUE(isSingleTableTournamentGameType(GameType::NlhSpinHeadsUp));
  EXPECT_TRUE(isSingleTableTournamentGameType(GameType::PloSpinHeadsUp));

  // MTT is NOT single-table
  EXPECT_FALSE(isSingleTableTournamentGameType(GameType::NlhMtt));
  EXPECT_FALSE(isSingleTableTournamentGameType(GameType::PloMtt));
  EXPECT_FALSE(isSingleTableTournamentGameType(GameType::NlhMttKnockout));
  EXPECT_FALSE(isSingleTableTournamentGameType(GameType::NlhCash));
}

// ─────────────────────────────────────────────────────────────────────────────
// Underlying type and numeric values
// ─────────────────────────────────────────────────────────────────────────────

TEST(GameTypeTest, UnderlyingTypeIsUint8)
{
  static_assert(std::is_same_v<std::underlying_type_t<GameType>, uint8_t>, "GameType should have uint8_t as underlying type");
  EXPECT_EQ(static_cast<uint8_t>(GameType::NlhMtt), 5u);
}
