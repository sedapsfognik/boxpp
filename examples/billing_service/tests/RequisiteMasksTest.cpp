// Card and IBAN masks of the Payplace requisite check (today's engine/game/utils/Util.cpp:130-211).

#include "logic/withdrawals/RequisiteMasks.hpp"

#include <gtest/gtest.h>

using billing::withdrawals::cardMaskMatchesCardNumber;
using billing::withdrawals::cardMaskMatchesPrefixSuffix;
using billing::withdrawals::getMaskIban;
using billing::withdrawals::ibanMaskMatchesIban;

TEST(RequisiteMasksTest, MaskIban)
{
  EXPECT_EQ(getMaskIban("UA21 3223 1300 0002 6007 2335 6600 1"), "UA213223+6001");
  EXPECT_EQ(getMaskIban("UA213223+6001"), "UA213223+6001");
  EXPECT_EQ(getMaskIban("UA21 32"), "UA2132");
  EXPECT_TRUE(ibanMaskMatchesIban("UA213223+6001", "UA213223130000026007233566001"));
  EXPECT_FALSE(ibanMaskMatchesIban("UA213223+6002", "UA213223130000026007233566001"));
}

TEST(RequisiteMasksTest, CardMasks)
{
  EXPECT_TRUE(cardMaskMatchesCardNumber("535838+6605", "5358385320016605"));
  EXPECT_TRUE(cardMaskMatchesCardNumber("5358+6605", "5358385320016605"));
  EXPECT_FALSE(cardMaskMatchesCardNumber("535839+6605", "5358385320016605"));
  EXPECT_FALSE(cardMaskMatchesCardNumber("535838******6605", "5358385320016605"));
  EXPECT_FALSE(cardMaskMatchesCardNumber("5358386605", "5358385320016605"));
  EXPECT_FALSE(cardMaskMatchesCardNumber("+", "5358385320016605"));
  EXPECT_TRUE(cardMaskMatchesPrefixSuffix("535838+6605", "535838", "6605"));
  EXPECT_FALSE(cardMaskMatchesPrefixSuffix("535838+6605", "5358", "6605"));
  EXPECT_TRUE(cardMaskMatchesPrefixSuffix("+6605", "", "6605"));
}
