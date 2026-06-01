#include "encoding.h"

#include <array>

namespace litelsm::encoding {

void put_fixed32(std::string& dst, uint32_t value) {
    char buf[4];
    for (int i = 0; i < 4; ++i) {
        buf[i] = static_cast<char>(value & 0xFF);
        value >>= 8;
    }
    dst.append(buf, sizeof(buf));
}

void put_fixed64(std::string& dst, uint64_t value) {
    char buf[8];
    for (int i = 0; i < 8; ++i) {
        buf[i] = static_cast<char>(value & 0xFF);
        value >>= 8;
    }
    dst.append(buf, sizeof(buf));
}

void put_varint64(std::string& dst, uint64_t value) {
    while (value >= 0x80) {
        dst.push_back(static_cast<char>((value & 0x7F) | 0x80));
        value >>= 7;
    }
    dst.push_back(static_cast<char>(value));
}

void put_length_prefixed(std::string& dst, std::string_view value) {
    put_varint64(dst, value.size());
    dst.append(value.data(), value.size());
}

bool get_fixed32(std::string_view& input, uint32_t& value) {
    if (input.size() < 4) return false;
    value = 0;
    for (int i = 0; i < 4; ++i) {
        value |= static_cast<uint32_t>(static_cast<unsigned char>(input[i])) << (8 * i);
    }
    input.remove_prefix(4);
    return true;
}

bool get_fixed64(std::string_view& input, uint64_t& value) {
    if (input.size() < 8) return false;
    value = 0;
    for (int i = 0; i < 8; ++i) {
        value |= static_cast<uint64_t>(static_cast<unsigned char>(input[i])) << (8 * i);
    }
    input.remove_prefix(8);
    return true;
}

bool get_varint64(std::string_view& input, uint64_t& value) {
    value = 0;
    for (int shift = 0; shift < 64 && !input.empty(); shift += 7) {
        const auto byte = static_cast<unsigned char>(input.front());
        input.remove_prefix(1);
        value |= static_cast<uint64_t>(byte & 0x7F) << shift;
        if ((byte & 0x80) == 0) {
            return true;
        }
    }
    return false;  // truncated or overflow
}

bool get_length_prefixed(std::string_view& input, std::string_view& value) {
    uint64_t len = 0;
    std::string_view cursor = input;
    if (!get_varint64(cursor, len)) return false;
    if (cursor.size() < len) return false;
    value = cursor.substr(0, len);
    cursor.remove_prefix(len);
    input = cursor;
    return true;
}

namespace {
// Lazily-built IEEE 802.3 CRC-32 lookup table (polynomial 0xEDB88320).
const std::array<uint32_t, 256>& crc_table() {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            t[i] = c;
        }
        return t;
    }();
    return table;
}
}  // namespace

uint32_t crc32(std::string_view data) {
    const auto& table = crc_table();
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char byte : data) {
        crc = table[(crc ^ byte) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

}  // namespace litelsm::encoding
