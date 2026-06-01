#include <gtest/gtest.h>

#include "memtable.h"

using litelsm::MemTable;
using litelsm::ValueType;

TEST(MemTable, PutThenGet) {
    MemTable mem;
    mem.put("a", "1");
    MemTable::Entry entry;
    ASSERT_TRUE(mem.get("a", &entry));
    EXPECT_EQ(entry.type, ValueType::kValue);
    EXPECT_EQ(entry.value, "1");
}

TEST(MemTable, OverwriteKeepsLatestValue) {
    MemTable mem;
    mem.put("k", "v1");
    mem.put("k", "v2");
    MemTable::Entry entry;
    ASSERT_TRUE(mem.get("k", &entry));
    EXPECT_EQ(entry.value, "v2");
    EXPECT_EQ(mem.count(), 1u);
}

TEST(MemTable, EraseWritesTombstone) {
    MemTable mem;
    mem.put("k", "v");
    mem.erase("k");
    MemTable::Entry entry;
    ASSERT_TRUE(mem.get("k", &entry));
    EXPECT_EQ(entry.type, ValueType::kTombstone);
}

TEST(MemTable, MissingKeyReturnsFalse) {
    MemTable mem;
    MemTable::Entry entry;
    EXPECT_FALSE(mem.get("nope", &entry));
}

TEST(MemTable, IterationIsKeySorted) {
    MemTable mem;
    mem.put("c", "3");
    mem.put("a", "1");
    mem.put("b", "2");
    std::string keys;
    for (const auto& [key, entry] : mem.table()) {
        keys += key;
    }
    EXPECT_EQ(keys, "abc");
}

TEST(MemTable, ApproximateSizeGrowsAndResets) {
    MemTable mem;
    EXPECT_EQ(mem.approximate_size(), 0u);
    mem.put("key", "value");
    EXPECT_GT(mem.approximate_size(), 0u);
    mem.clear();
    EXPECT_EQ(mem.approximate_size(), 0u);
    EXPECT_TRUE(mem.empty());
}
