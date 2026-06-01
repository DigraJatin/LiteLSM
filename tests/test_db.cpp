#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <string>

#include "litelsm/db.h"

namespace fs = std::filesystem;
using litelsm::DB;
using litelsm::Options;
using litelsm::Status;

class DBTest : public ::testing::Test {
protected:
    void SetUp() override {
        dir_ = (fs::temp_directory_path() /
                ("litelsm_db_" +
                 std::to_string(reinterpret_cast<uintptr_t>(this)) + "_" +
                 std::to_string(::testing::UnitTest::GetInstance()->random_seed())))
                   .string();
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }
    void TearDown() override {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }

    std::unique_ptr<DB> open(Options opts = {}) {
        std::unique_ptr<DB> db;
        EXPECT_TRUE(DB::Open(opts, dir_, &db).ok());
        return db;
    }

    std::string dir_;
};

TEST_F(DBTest, PutGetBasic) {
    auto db = open();
    ASSERT_TRUE(db->Put("name", "alice").ok());
    std::string value;
    ASSERT_TRUE(db->Get("name", &value).ok());
    EXPECT_EQ(value, "alice");
}

TEST_F(DBTest, GetMissingReturnsNotFound) {
    auto db = open();
    std::string value;
    EXPECT_TRUE(db->Get("ghost", &value).is_not_found());
}

TEST_F(DBTest, OverwriteReturnsLatest) {
    auto db = open();
    ASSERT_TRUE(db->Put("k", "v1").ok());
    ASSERT_TRUE(db->Put("k", "v2").ok());
    std::string value;
    ASSERT_TRUE(db->Get("k", &value).ok());
    EXPECT_EQ(value, "v2");
}

TEST_F(DBTest, DeleteHidesKey) {
    auto db = open();
    ASSERT_TRUE(db->Put("k", "v").ok());
    ASSERT_TRUE(db->Delete("k").ok());
    std::string value;
    EXPECT_TRUE(db->Get("k", &value).is_not_found());
}

TEST_F(DBTest, EmptyKeyRejected) {
    auto db = open();
    EXPECT_EQ(db->Put("", "v").code(), Status::Code::kInvalidArgument);
}

TEST_F(DBTest, DataSurvivesFlushToSSTable) {
    auto db = open();
    for (int i = 0; i < 200; ++i) {
        ASSERT_TRUE(db->Put("key" + std::to_string(i), "val" + std::to_string(i)).ok());
    }
    ASSERT_TRUE(db->Flush().ok());
    std::string value;
    ASSERT_TRUE(db->Get("key150", &value).ok());
    EXPECT_EQ(value, "val150");
}

TEST_F(DBTest, DataPersistsAcrossReopen) {
    {
        auto db = open();
        ASSERT_TRUE(db->Put("persist", "yes").ok());
        // Leaves data in the WAL (no explicit flush) to test replay.
    }
    {
        auto db = open();
        std::string value;
        ASSERT_TRUE(db->Get("persist", &value).ok());
        EXPECT_EQ(value, "yes");
    }
}

TEST_F(DBTest, FlushedDataPersistsAcrossReopen) {
    {
        auto db = open();
        for (int i = 0; i < 100; ++i) {
            ASSERT_TRUE(db->Put("k" + std::to_string(i), std::to_string(i)).ok());
        }
        ASSERT_TRUE(db->Flush().ok());
    }
    {
        auto db = open();
        std::string value;
        ASSERT_TRUE(db->Get("k99", &value).ok());
        EXPECT_EQ(value, "99");
    }
}

TEST_F(DBTest, CompactionPreservesLiveAndDropsDeleted) {
    Options opts;
    opts.memtable_size_bytes = 256;  // force frequent flushes
    opts.compaction_trigger = 2;
    auto db = open(opts);

    for (int i = 0; i < 500; ++i) {
        ASSERT_TRUE(db->Put("user" + std::to_string(i), "data" + std::to_string(i)).ok());
    }
    ASSERT_TRUE(db->Delete("user10").ok());
    ASSERT_TRUE(db->Compact().ok());

    std::string value;
    ASSERT_TRUE(db->Get("user250", &value).ok());
    EXPECT_EQ(value, "data250");
    EXPECT_TRUE(db->Get("user10", &value).is_not_found());
}

TEST_F(DBTest, OverwriteAcrossSSTablesReturnsNewest) {
    Options opts;
    opts.memtable_size_bytes = 128;
    auto db = open(opts);

    ASSERT_TRUE(db->Put("k", "old").ok());
    ASSERT_TRUE(db->Flush().ok());
    ASSERT_TRUE(db->Put("k", "new").ok());
    ASSERT_TRUE(db->Flush().ok());

    std::string value;
    ASSERT_TRUE(db->Get("k", &value).ok());
    EXPECT_EQ(value, "new");
}
