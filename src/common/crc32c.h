#pragma once

#include <cstdint>
#include <string_view>

namespace titankv::crc32c {

// Extends an existing crc with additional data (header + payload)
uint32_t Extend(uint32_t crc, std::string_view data);

// Returns CRC32C of data
uint32_t Value(std::string_view data);

inline constexpr uint32_t kMaskDelta = 0xa282ead8U;

// Return a masked representation of crc
// important because It is problematic to compute the CRC of a string that contains embedded CRCs
inline uint32_t Mask(uint32_t crc) {
  // Rotate right by 15 bits and add a constant.
  return ((crc >> 15) | (crc << 17)) + kMaskDelta;
}

// Return the crc of masked representation
inline uint32_t Unmask(uint32_t masked_crc) {
  uint32_t rot = masked_crc - kMaskDelta;
  return ((rot >> 17) | (rot << 15));
}

}  // namespace titankv::crc32c
