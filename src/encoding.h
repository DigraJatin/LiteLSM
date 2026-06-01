#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// Internal binary encoding helpers shared by the WAL and SSTable formats.
// All multi-byte fixed integers are stored little-endian for portability
// across architectures; variable-length integers use LEB128-style varints.
namespace litelsm::encoding {

// Appends `value` to `dst` as a little-endian 32-bit integer.
void put_fixed32(std::string& dst, uint32_t value);

// Appends `value` to `dst` as a little-endian 64-bit integer.
void put_fixed64(std::string& dst, uint64_t value);

// Appends `value` to `dst` as a base-128 varint (1-10 bytes).
void put_varint64(std::string& dst, uint64_t value);

// Appends `value` length-prefixed with a varint, followed by its bytes.
void put_length_prefixed(std::string& dst, std::string_view value);

// Reads a little-endian 32-bit integer from `input`, advancing it.
// Returns false if there are not enough bytes.
bool get_fixed32(std::string_view& input, uint32_t& value);

// Reads a little-endian 64-bit integer from `input`, advancing it.
bool get_fixed64(std::string_view& input, uint64_t& value);

// Reads a base-128 varint from `input`, advancing it.
bool get_varint64(std::string_view& input, uint64_t& value);

// Reads a varint-length-prefixed byte string from `input`, advancing it.
bool get_length_prefixed(std::string_view& input, std::string_view& value);

// Computes the IEEE 802.3 CRC-32 checksum of `data`. Used to detect torn
// or corrupted records when replaying the write-ahead log.
uint32_t crc32(std::string_view data);

}  // namespace litelsm::encoding
