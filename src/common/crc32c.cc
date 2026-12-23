#include "common/crc32c.h"

#include <array>

namespace titankv::crc32c {
namespace {

// Reversed Castagnoli polynomial used by CRC32C
constexpr uint32_t kPolynomial = 0x82F63B78U;

constexpr std::array<uint32_t, 256> GenerateTable() {
  std::array<uint32_t, 256> table{};
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t crc = i;
    for (int j = 0; j < 8; ++j) {
      // first bit is 1 or 0
      crc = (crc & 1) ? ((crc >> 1) ^ kPolynomial) : (crc >> 1);
    }
    table[i] = crc;
  }
  return table;
}

// creation of kTable on compilation
constexpr auto kTable = GenerateTable();

}  // namespace

uint32_t Extend(uint32_t crc, std::string_view data) {
  // Invert bits before starting (standard CRC32 pre conditioning)
  uint32_t c = crc ^ 0xFFFFFFFFU;

  for (unsigned char byte : data) {
    c = kTable[(c ^ byte) & 0xFFU] ^ (c >> 8);
  }

  // Invert bits back when done (standard CRC32 post-conditioning)
  return c ^ 0xFFFFFFFFU;
}

uint32_t Value(std::string_view data) { return Extend(0, data); }

}  // namespace titankv::crc32c
