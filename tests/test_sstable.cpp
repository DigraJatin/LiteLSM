#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "sstable.h"

namespace fs = std::filesystem;
using litelsm::SSTableReader;
using litelsm::SSTableWriter;
using litelsm::ValueType;

namespace {
std::string temp_sst() {
    static std::atomic<uint64_t> counter{0};
    const fs::path p = fs::temp_directory_path() /
                       ("litelsm_sst_" + std::to_string(counter.fetch_add(1)) + ".sst");
    return p.string();
}
}  // namespace

class SSTableTest : public ::testing::Test {
protected:
    void SetUp() override { path_ = temp_sst(); }
    void TearDown() override {
        std::error_code ec;
        fs::remove(path_, ec);
    }
    std::string path_;
};

TEST_F(SSTableTest, WriteThenLookupExistingKeys) {
    SSTableWriter writer;
    ASSERT_TRUE(writer.open(path_).ok());
    ASSERT_TRUE(writer.add("apple", ValueType::kValue, "red").ok());
    ASSERT_TRUE(writer.add("banana", ValueType::kValue, "yellow").ok());
    ASSERT_TRUE(writer.add("cherry", ValueType::kValue, "dark").ok());
    ASSERT_TRUE(writer.finish().ok());

    SSTableReader reader;
    ASSERT_TRUE(reader.open(path_).ok());

    SSTableReader::LookupResult r;
    ASSERT_TRUE(reader.get("banana", &r).ok());
    ASSERT_TRUE(r.found);
    EXPECT_EQ(r.type, ValueType::kValue);
    EXPECT_EQ(r.value, "yellow");
}

TEST_F(SSTableTest, MissingKeyNotFound) {
    SSTableWriter writer;
    ASSERT_TRUE(writer.open(path_).ok());
    ASSERT_TRUE(writer.add("a", ValueType::kValue, "1").ok());
    ASSERT_TRUE(writer.finish().ok());

    SSTableReader reader;
    ASSERT_TRUE(reader.open(path_).ok());
    SSTableReader::LookupResult r;
    ASSERT_TRUE(reader.get("zzz", &r).ok());
    EXPECT_FALSE(r.found);
}

TEST_F(SSTableTest, TombstonePreserved) {
    SSTableWriter writer;
    ASSERT_TRUE(writer.open(path_).ok());
    ASSERT_TRUE(writer.add("gone", ValueType::kTombstone, "").ok());
    ASSERT_TRUE(writer.finish().ok());

    SSTableReader reader;
    ASSERT_TRUE(reader.open(path_).ok());
    SSTableReader::LookupResult r;
    ASSERT_TRUE(reader.get("gone", &r).ok());
    ASSERT_TRUE(r.found);
    EXPECT_EQ(r.type, ValueType::kTombstone);
}

TEST_F(SSTableTest, ReadAllReturnsSortedRecords) {
    SSTableWriter writer;
    ASSERT_TRUE(writer.open(path_).ok());
    ASSERT_TRUE(writer.add("a", ValueType::kValue, "1").ok());
    ASSERT_TRUE(writer.add("b", ValueType::kValue, "2").ok());
    ASSERT_TRUE(writer.add("c", ValueType::kValue, "3").ok());
    ASSERT_TRUE(writer.finish().ok());

    SSTableReader reader;
    ASSERT_TRUE(reader.open(path_).ok());
    std::vector<SSTableReader::Record> records;
    ASSERT_TRUE(reader.read_all(&records).ok());
    ASSERT_EQ(records.size(), 3u);
    EXPECT_EQ(records[0].key, "a");
    EXPECT_EQ(records[2].value, "3");
}

TEST_F(SSTableTest, OpenRejectsCorruptMagic) {
    SSTableWriter writer;
    ASSERT_TRUE(writer.open(path_).ok());
    ASSERT_TRUE(writer.add("a", ValueType::kValue, "1").ok());
    ASSERT_TRUE(writer.finish().ok());

    // Corrupt the magic number in the footer (last 8 bytes).
    {
        std::fstream f(path_, std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(-1, std::ios::end);
        char zero = 0;
        f.write(&zero, 1);
    }

    SSTableReader reader;
    EXPECT_FALSE(reader.open(path_).ok());
}
