#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "encoding.h"

using namespace litelsm::encoding;

TEST(Encoding, Fixed32RoundTrip) {
    std::string buf;
    put_fixed32(buf, 0xDEADBEEF);
    std::string_view view{buf};
    uint32_t out = 0;
    ASSERT_TRUE(get_fixed32(view, out));
    EXPECT_EQ(out, 0xDEADBEEFu);
    EXPECT_TRUE(view.empty());
}

TEST(Encoding, Fixed64RoundTrip) {
    std::string buf;
    put_fixed64(buf, 0x0123456789ABCDEFULL);
    std::string_view view{buf};
    uint64_t out = 0;
    ASSERT_TRUE(get_fixed64(view, out));
    EXPECT_EQ(out, 0x0123456789ABCDEFULL);
}

TEST(Encoding, VarintRoundTripVariousMagnitudes) {
    const uint64_t values[] = {0, 1, 127, 128, 300, 16384, 1ULL << 35, ~0ULL};
    for (uint64_t v : values) {
        std::string buf;
        put_varint64(buf, v);
        std::string_view view{buf};
        uint64_t out = 0;
        ASSERT_TRUE(get_varint64(view, out)) << "value=" << v;
        EXPECT_EQ(out, v);
        EXPECT_TRUE(view.empty());
    }
}

TEST(Encoding, LengthPrefixedRoundTrip) {
    std::string buf;
    put_length_prefixed(buf, "hello");
    put_length_prefixed(buf, "");
    put_length_prefixed(buf, "world!");
    std::string_view view{buf};
    std::string_view a, b, c;
    ASSERT_TRUE(get_length_prefixed(view, a));
    ASSERT_TRUE(get_length_prefixed(view, b));
    ASSERT_TRUE(get_length_prefixed(view, c));
    EXPECT_EQ(a, "hello");
    EXPECT_EQ(b, "");
    EXPECT_EQ(c, "world!");
}

TEST(Encoding, GetFixedFailsWhenTruncated) {
    std::string buf;
    put_fixed32(buf, 42);
    buf.pop_back();
    std::string_view view{buf};
    uint32_t out = 0;
    EXPECT_FALSE(get_fixed32(view, out));
}

TEST(Encoding, Crc32IsStableAndDetectsChanges) {
    const uint32_t a = crc32("the quick brown fox");
    const uint32_t b = crc32("the quick brown fox");
    const uint32_t c = crc32("the quick brown fox.");
    EXPECT_EQ(a, b);
    EXPECT_NE(a, c);
    EXPECT_EQ(crc32(""), 0u);
}
