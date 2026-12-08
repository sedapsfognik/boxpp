// boxpp/service/LogPreview.hpp — how message bodies appear in log lines.

#include <string>

#include <boxpp/service/LogPreview.hpp>
#include <gtest/gtest.h>

TEST(LogPreviewTest, AsciiAndWhitespaceStayAsTheyAre)
{
  EXPECT_EQ(boxpp_body_preview("{\"text\":\"hi\"}\n\tok"), "{\"text\":\"hi\"}\n\tok");
}

TEST(LogPreviewTest, Utf8TextStaysReadable)
{
  EXPECT_EQ(boxpp_body_preview("шоти"), "шоти");           // Cyrillic, 2-byte
  EXPECT_EQ(boxpp_body_preview("日本語 ok"), "日本語 ok"); // 3-byte
  EXPECT_EQ(boxpp_body_preview("ping 🏓"), "ping 🏓");     // 4-byte
  EXPECT_EQ(boxpp_body_preview("café"), "café");
}

TEST(LogPreviewTest, ControlBytesAreEscaped)
{
  EXPECT_EQ(boxpp_body_preview(std::string("a\rb\x1b[31m\x7f", 9)), "a\\x0db\\x1b[31m\\x7f");
  EXPECT_EQ(boxpp_body_preview(std::string("\0x", 2)), "\\x00x");
  EXPECT_EQ(boxpp_body_preview("\xC2\x85"), "\\xc2\\x85"); // C1 control U+0085
}

TEST(LogPreviewTest, InvalidUtf8IsEscaped)
{
  EXPECT_EQ(boxpp_body_preview("\xff\xfe"), "\\xff\\xfe");          // never valid
  EXPECT_EQ(boxpp_body_preview("\xC0\xAF"), "\\xc0\\xaf");          // overlong '/'
  EXPECT_EQ(boxpp_body_preview("\xED\xA0\x80"), "\\xed\\xa0\\x80"); // UTF-16 surrogate
  EXPECT_EQ(boxpp_body_preview("\xD1"), "\\xd1");                   // truncated sequence
  EXPECT_EQ(boxpp_body_preview("\x80ok"), "\\x80ok");               // stray continuation byte
}

TEST(LogPreviewTest, CapCutsByBytesAndEscapesAHalfCharacter)
{
  // "шоти" is 8 bytes; a 3-byte cap keeps "ш" and escapes the first byte of "о"
  EXPECT_EQ(boxpp_body_preview("шоти", 3), "ш\\xd0...(8 bytes total)");
  EXPECT_EQ(boxpp_body_preview("abcdef", 4), "abcd...(6 bytes total)");
}
