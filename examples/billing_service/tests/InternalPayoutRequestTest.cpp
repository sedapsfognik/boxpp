// What the Internal provider's payout keeps as its request (InternalPp.cpp:33-34, 92-108): whole hryvnias
// (kopecks cut off), UAH, the card without spaces (masked here), a one-element array.

#include "psps/house/InternalPayoutRequest.hpp"

#include <gtest/gtest.h>

namespace
{

using billing::psps::house::getCardWithoutSpaces;
using billing::psps::house::getMaskedCard;
using billing::psps::house::getPayoutRequestText;

TEST(InternalPayoutRequest, CardWithoutSpaces)
{
  EXPECT_EQ(getCardWithoutSpaces("4111 1111 1111 1111"), "4111111111111111");
  EXPECT_EQ(getCardWithoutSpaces(" 4111111111111111 "), "4111111111111111");
  EXPECT_EQ(getCardWithoutSpaces(""), "");
}

TEST(InternalPayoutRequest, MaskedCard)
{
  EXPECT_EQ(getMaskedCard("4111111111111111"), "411111+1111");
  EXPECT_EQ(getMaskedCard("5375411234567890"), "537541+7890");
  EXPECT_EQ(getMaskedCard("1234567890"), "123456+7890");
  EXPECT_EQ(getMaskedCard("123456789"), "*********");
  EXPECT_EQ(getMaskedCard(""), "");
}

TEST(InternalPayoutRequest, WholeHryvniasKopecksCut)
{
  EXPECT_EQ(getPayoutRequestText(123499, "4111 1111 1111 1111", "550e8400-e29b-41d4-a716-446655440000"),
            R"([{"amount":"1234","currency":"UAH","details[card]":"411111+1111","method":"card","paymentNo":"550e8400-e29b-41d4-a716-446655440000"}])");
  EXPECT_EQ(getPayoutRequestText(99, "", "u"), R"([{"amount":"0","currency":"UAH","details[card]":"","method":"card","paymentNo":"u"}])");
}

} // namespace
