#include "common/coding.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace titankv {
// 32-bit handling

// appends unsigned integer to dst
void PutFixed32(std::string* dst, uint32_t value) {
  char buf[sizeof(value)];
  EncodeFixed32(buf, value);
  dst->append(buf, sizeof(buf));
}

// put as varint form
void PutVarint32(std::string* dst, uint32_t value) {
  uint8_t buf[5];
  int i = 0;
  while (value >= 0x80) {
    buf[i++] = static_cast<uint8_t>((value & 0x7F) | 0x80);
    value >>= 7;
  }
  buf[i++] = static_cast<uint8_t>(value);
  dst->append(reinterpret_cast<const char*>(buf), i);
}

// Reads 7 bits from input in each round and shifts to place
// until MSB is unset, false on truncation or 32-bit overflow, *input won't be changed
bool GetVarint32(std::string_view* input, uint32_t* value) {
  uint32_t result = 0;
  uint32_t shift = 0;

  for (size_t i = 0; i < input->size(); i++) {
    const uint8_t byte = static_cast<uint8_t>((*input)[i]);

    // Check for 32-bit overflow: only the lowest 4 bits (0x0F) can be used, and the 0x80 bit must
    // be off.
    if (shift == 28 && byte > 0x0F) {
      return false;
    }

    if ((byte & 0x80) != 0) {
      // continuation bit is set: take lower 7 bits and keep going.
      result |= static_cast<uint32_t>(byte & 0x7F) << shift;
      shift += 7;
    } else {
      // continuation bit is off: final byte.
      result |= static_cast<uint32_t>(byte) << shift;
      *value = result;
      input->remove_prefix(i + 1);
      return true;
    }
  }

  // reached the end of input without a byte with 0x80 unset (truncated)
  return false;
}

// 64-bit handling

// appends unsigned integer to dst
void PutFixed64(std::string* dst, uint64_t value) {
  char buf[sizeof(value)];
  EncodeFixed64(buf, value);
  dst->append(buf, sizeof(buf));
}

// put as varint form
void PutVarint64(std::string* dst, uint64_t value) {
  uint8_t buf[10];
  int i = 0;
  while (value >= 0x80) {
    buf[i++] = static_cast<uint8_t>((value & 0x7F) | 0x80);
    value >>= 7;
  }
  buf[i++] = static_cast<uint8_t>(value);
  dst->append(reinterpret_cast<const char*>(buf), i);
}

// takes 7 bits from input in each round and shifts to place
// until 0x80 is off, if ends before it is off- false, *input won't be changed
bool GetVarint64(std::string_view* input, uint64_t* value) {
  uint64_t result = 0;
  uint64_t shift = 0;

  for (size_t i = 0; i < input->size(); i++) {
    const uint8_t byte = static_cast<uint8_t>((*input)[i]);

    // Check for 64-bit overflow: only the lowest 4 bits (0x0F) can be used, and the 0x80 bit must
    // be off.
    if (shift == 63 && byte > 0x01) {
      return false;
    }

    if ((byte & 0x80) != 0) {
      // continuation bit is set: take lower 7 bits and keep going.
      result |= static_cast<uint64_t>(byte & 0x7F) << shift;
      shift += 7;
    } else {
      // continuation bit is off: final byte.
      result |= static_cast<uint64_t>(byte) << shift;
      *value = result;
      input->remove_prefix(i + 1);
      return true;
    }
  }

  // reached the end of input without a byte with 0x80 unset (truncated)
  return false;
}

}  // namespace titankv
