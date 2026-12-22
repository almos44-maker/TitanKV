#include "common/coding.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string_view>

namespace titankv {

TEST(CodingTest, EncodeDecode32) {
  char dst[4];
  // MSB set 0x84 to catch sign extension
  const uint32_t val = 0x84030201;
  EncodeFixed32(dst, val);
  ASSERT_EQ(static_cast<uint8_t>(dst[0]), 0x01);
  ASSERT_EQ(static_cast<uint8_t>(dst[1]), 0x02);
  ASSERT_EQ(static_cast<uint8_t>(dst[2]), 0x03);
  ASSERT_EQ(static_cast<uint8_t>(dst[3]), 0x84);
  ASSERT_EQ(DecodeFixed32(dst), val);
}

TEST(CodingTest, EncodeDecode64) {
  char dst[8];
  // MSB set 0x84 to catch sign extension
  const uint64_t val = 0x8807060504030201;
  EncodeFixed64(dst, val);
  ASSERT_EQ(static_cast<uint8_t>(dst[0]), 0x01);
  ASSERT_EQ(static_cast<uint8_t>(dst[1]), 0x02);
  ASSERT_EQ(static_cast<uint8_t>(dst[2]), 0x03);
  ASSERT_EQ(static_cast<uint8_t>(dst[3]), 0x04);
  ASSERT_EQ(static_cast<uint8_t>(dst[4]), 0x05);
  ASSERT_EQ(static_cast<uint8_t>(dst[5]), 0x06);
  ASSERT_EQ(static_cast<uint8_t>(dst[6]), 0x07);
  ASSERT_EQ(static_cast<uint8_t>(dst[7]), 0x88);
  ASSERT_EQ(DecodeFixed64(dst), val);
}

TEST(CodingTest, PutVarint32) {
  std::string dst;
  // 0-> 1 byte [0x00]
  PutVarint32(&dst, 0);
  ASSERT_EQ(dst.size(), 1);
  ASSERT_EQ(static_cast<uint8_t>(dst[0]), 0x00);

  // 127 -> 1 byte [0x7F]
  dst.clear();
  PutVarint32(&dst, 127);
  ASSERT_EQ(dst.size(), 1);
  ASSERT_EQ(static_cast<uint8_t>(dst[0]), 0x7F);

  // 128 -> 2 bytes [0x80, 0x01]
  dst.clear();
  PutVarint32(&dst, 128);
  ASSERT_EQ(dst.size(), 2);
  ASSERT_EQ(static_cast<uint8_t>(dst[0]), 0x80);
  ASSERT_EQ(static_cast<uint8_t>(dst[1]), 0x01);

  // 16384 (1 << 14) -> 3 bytes: [0x80, 0x80, 0x01]
  dst.clear();
  PutVarint32(&dst, 16384);
  ASSERT_EQ(dst.size(), 3);
  ASSERT_EQ(static_cast<uint8_t>(dst[0]), 0x80);
  ASSERT_EQ(static_cast<uint8_t>(dst[1]), 0x80);
  ASSERT_EQ(static_cast<uint8_t>(dst[2]), 0x01);
}

TEST(CodingTest, PutGetVarintRoundtrip32) {
  std::string dst;
  // pack multiple values of different byte lengths
  const uint32_t expected[] = {0, 1, 127, 128, 16383, 16384, 0x84030201, UINT32_MAX};
  for (uint32_t v : expected) {
    PutVarint32(&dst, v);
  }

  std::string_view input(dst);
  for (uint32_t v : expected) {
    uint32_t actual = 0;
    ASSERT_TRUE(GetVarint32(&input, &actual));
    ASSERT_EQ(actual, v);
  }
  // All bytes consumed
  ASSERT_TRUE(input.empty());

  // for Error must return false and leave input unchanged
  uint32_t dummy = 0;

  std::string_view empty_input("");
  ASSERT_FALSE(GetVarint32(&empty_input, &dummy));

  // Truncated varint (MSB 0x80 is set, no trailing byte)
  std::string_view truncated("\x80\x80", 2);
  ASSERT_FALSE(GetVarint32(&truncated, &dummy));
  ASSERT_EQ(truncated.size(), 2);

  // 32-bit overflow (5th byte > 0x0F)
  std::string_view overflow("\x80\x80\x80\x80\x10", 5);
  ASSERT_FALSE(GetVarint32(&overflow, &dummy));
  ASSERT_EQ(overflow.size(), 5);
}

TEST(CodingTest, LengthPrefixedRoundtrip) {
  std::string dst;

  // Roundtrip with edge cases: empty string, binary data with '\0', and >128 bytes
  const std::string long_str(300, 'x');
  const std::string binary_str("abc\0def", 7);
  const std::vector<std::string_view> expected = {"", "user123", binary_str, long_str};

  for (std::string_view s : expected) {
    PutLengthPrefixedSlice(&dst, s);
  }

  std::string_view input(dst);
  for (std::string_view s : expected) {
    std::string_view actual;
    ASSERT_TRUE(GetLengthPrefixedSlice(&input, &actual));
    ASSERT_EQ(actual, s);
  }
  ASSERT_TRUE(input.empty());

  // error cases
  std::string_view dummy;
  // empty
  std::string_view empty_buf("");
  ASSERT_FALSE(GetLengthPrefixedSlice(&empty_buf, &dummy));

  // Truncated- length prefix says 10 bytes, but only 3 bytes remain
  std::string truncated;
  PutVarint32(&truncated, 10);
  truncated.append("abc");

  std::string_view bad_input(truncated);
  ASSERT_FALSE(GetLengthPrefixedSlice(&bad_input, &dummy));
}

TEST(CodingTest, PutFixed64ExactBytes) {
  std::string dst;
  const uint64_t val = 0x0807060504030201ULL;
  PutFixed64(&dst, val);

  ASSERT_EQ(dst.size(), 8);
  for (uint8_t i = 0; i < 8; ++i) {
    ASSERT_EQ(static_cast<uint8_t>(dst[i]), i + 1);
  }
  ASSERT_EQ(DecodeFixed64(dst.data()), val);
}

TEST(CodingTest, Varint64MaxRoundTrip) {
  std::string dst;
  const uint64_t max_val = std::numeric_limits<uint64_t>::max();
  PutVarint64(&dst, max_val);

  // Max uint64 requires ceil(64 / 7) = 10 bytes
  ASSERT_EQ(dst.size(), 10);

  std::string_view input(dst);
  uint64_t decoded = 0;
  ASSERT_TRUE(GetVarint64(&input, &decoded));
  ASSERT_EQ(decoded, max_val);
  ASSERT_TRUE(input.empty());
}

TEST(CodingTest, Varint64RejectsOverlong) {
  // 9 bytes with continuation bit (0x80) set, followed by 0x02 on the 10th byte.
  // Only 0x00 or 0x01 is valid on the 10th byte (bit 63).
  std::string overlong(9, '\x80');
  overlong.push_back('\x02');

  std::string_view input(overlong);
  uint64_t decoded = 0;
  ASSERT_FALSE(GetVarint64(&input, &decoded));
  // Must remain unchanged on failure
  ASSERT_EQ(input.size(), 10);
}

}  // namespace titankv
