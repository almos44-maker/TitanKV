#include "common/crc32c.h"

#include <gtest/gtest.h>

#include <string>

namespace titankv::crc32c {
namespace {

TEST(Crc32cTest, StandardTestVectors) {
  // Empty string must produce 0
  ASSERT_EQ(Value(""), 0U);

  // RFC 3720 test vector for CRC32C (Castagnoli)
  ASSERT_EQ(Value("123456789"), 0xE3069283U);

  // 32 zero bytes (also standard RFC 3720 vector)
  std::string zeros(32, '\x00');
  ASSERT_EQ(Value(zeros), 0x8A9136AAU);
}

TEST(Crc32cTest, ExtendMatchesFullValue) {
  const std::string full = "hello world, this is a WAL record payload";
  const uint32_t expected = Value(full);

  // Compute incrementally in two parts (like WAL header + payload)
  uint32_t incremental = Value("hello world, ");
  incremental = Extend(incremental, "this is a WAL record payload");

  ASSERT_EQ(incremental, expected);
}

TEST(Crc32cTest, DetectsSingleBitFlip) {
  std::string data = "important database key-value";
  const uint32_t original_crc = Value(data);

  // Flip the lowest bit of the 5th byte
  data[4] ^= 0x01;
  ASSERT_NE(Value(data), original_crc);
}

TEST(Crc32cTest, MaskAndUnmask) {
  const uint32_t crc = Value("some wal payload");
  const uint32_t masked = Mask(crc);

  // Masked value must differ from the raw CRC
  ASSERT_NE(masked, crc);

  // unmasking restores the original CRC
  ASSERT_EQ(Unmask(masked), crc);
}

}  // namespace
}  // namespace titankv::crc32c
