#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace titankv {
// 32-bit handling

// Encode Little Endian
inline void EncodeFixed32(char* dst, uint32_t value) {
  dst[0] = static_cast<char>(value & 0xFFu);
  dst[1] = static_cast<char>((value >> 8) & 0xFFu);
  dst[2] = static_cast<char>((value >> 16) & 0xFFu);
  dst[3] = static_cast<char>((value >> 24) & 0xFFu);
}

inline uint32_t DecodeFixed32(const char* src) {
  // byte cast to uint8_t to avoid signed char sign-extension
  const auto* p = reinterpret_cast<const uint8_t*>(src);
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

// appends unsigned integer to dst
void PutFixed32(std::string* dst, uint32_t value);

// put as varint form
void PutVarint32(std::string* dst, uint32_t value);

// takes 7 bits from input in each round and shifts to place
// until 0x80 is off, if ends before it is off- false, *input won't be changed
bool GetVarint32(std::string_view* input, uint32_t* value);

// 64-bit handling

inline void EncodeFixed64(char* dst, uint64_t value) {
  dst[0] = static_cast<char>(value & 0xFFu);
  dst[1] = static_cast<char>((value >> 8) & 0xFFu);
  dst[2] = static_cast<char>((value >> 16) & 0xFFu);
  dst[3] = static_cast<char>((value >> 24) & 0xFFu);
  dst[4] = static_cast<char>((value >> 32) & 0xFFu);
  dst[5] = static_cast<char>((value >> 40) & 0xFFu);
  dst[6] = static_cast<char>((value >> 48) & 0xFFu);
  dst[7] = static_cast<char>((value >> 56) & 0xFFu);
}

inline uint64_t DecodeFixed64(const char* src) {
  // byte cast to uint8_t to avoid signed char sign-extension
  const auto* p = reinterpret_cast<const uint8_t*>(src);
  return static_cast<uint64_t>(p[0]) | (static_cast<uint64_t>(p[1]) << 8) |
         (static_cast<uint64_t>(p[2]) << 16) | (static_cast<uint64_t>(p[3]) << 24) |
         (static_cast<uint64_t>(p[4]) << 32) | (static_cast<uint64_t>(p[5]) << 40) |
         (static_cast<uint64_t>(p[6]) << 48) | (static_cast<uint64_t>(p[7]) << 56);
}

// appends unsigned integer to dst
void PutFixed64(std::string* dst, uint64_t value);

// put as varint form
void PutVarint64(std::string* dst, uint64_t value);

// takes 7 bits from input in each round and shifts to place
// until 0x80 is off, if ends before it is off- false, *input won't be changed
bool GetVarint64(std::string_view* input, uint64_t* value);

// returns the number of bytes PutVarint catches.
// here uint 32 gets implicit promotion by compiler, so one function is ok for both
inline int VarintLength(uint64_t value) {
  int len = 1;
  while (value >= 0x80) {
    value >>= 7;
    len++;
  }
  return len;
}

// Appends a length prefixed string_view to dst (varint32 length + raw bytes)
inline void PutLengthPrefixedSlice(std::string* dst, std::string_view value) {
  PutVarint32(dst, static_cast<uint32_t>(value.size()));
  dst->append(value.data(), value.size());
}

// Decodes a length prefixed string_view from input into result and advances input.
// Returns false if input is truncated or corrupted.
inline bool GetLengthPrefixedSlice(std::string_view* input, std::string_view* result) {
  uint32_t len = 0;
  if (!GetVarint32(input, &len) || input->size() < len) {
    return false;
  }
  *result = input->substr(0, len);
  input->remove_prefix(len);
  return true;
}

}  // namespace titankv
