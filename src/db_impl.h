#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "litelsm/db.h"
#include "memtable.h"
#include "sstable.h"
#include "wal.h"

namespace litelsm {

// Concrete LSM-tree engine implementing the public DB interface.
//
// On-disk layout inside the database directory:
//   wal.log          -> write-ahead log for the active MemTable
//   MANIFEST         -> ordered list of live SSTable file numbers
//   NNNNNN.sst       -> immutable sorted tables (higher number == newer)
class DBImpl final : public DB {
public:
    explicit DBImpl(Options options, std::string path);
    ~DBImpl() override;

    Status open();

    Status Put(const std::string& key, const std::string& value) override;
    Status Get(const std::string& key, std::string* value) override;
    Status Delete(const std::string& key) override;
    Status Flush() override;
    Status Compact() override;

private:
    // Writes a single mutation: WAL append followed by MemTable apply.
    Status write(ValueType type, const std::string& key, const std::string& value);

    // Persists the active MemTable to a new SSTable and rotates the WAL.
    // Caller must hold mutex_.
    Status flush_locked();

    // Triggers compaction if the SSTable count exceeds the threshold.
    Status maybe_compact_locked();

    // Manifest helpers.
    Status load_manifest();
    Status save_manifest_locked();

    std::string sstable_path(uint64_t number) const;
    std::string wal_path() const;
    std::string manifest_path() const;

    Options options_;
    std::string path_;

    mutable std::mutex mutex_;
    MemTable mem_;
    WriteAheadLog wal_;

    // SSTable readers ordered oldest-first; the back() is the newest table.
    std::vector<std::unique_ptr<SSTableReader>> tables_;
    std::vector<uint64_t> table_numbers_;
    uint64_t next_file_number_ = 1;
};

}  // namespace litelsm
