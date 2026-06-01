#pragma once

#include <memory>
#include <string>

#include "litelsm/options.h"
#include "litelsm/status.h"

namespace litelsm {

// DB is the public handle to an embedded LSM-tree key-value store.
//
// Architecture (write path):
//   Put/Delete -> append to Write-Ahead Log -> apply to in-memory MemTable.
//   When the MemTable fills up it is flushed to an immutable on-disk SSTable
//   and the WAL is rotated. SSTables are periodically merged by compaction.
//
// Read path:
//   Get checks the MemTable first (most recent data), then scans SSTables
//   from newest to oldest, returning the first match (including tombstones).
//
// The handle is thread-safe: concurrent calls from multiple threads are
// synchronized internally.
class DB {
public:
    virtual ~DB() = default;

    // Opens (or creates) a database rooted at `path`. On success `*out`
    // owns the handle. The caller controls the lifetime via unique_ptr.
    static Status Open(const Options& options,
                       const std::string& path,
                       std::unique_ptr<DB>* out);

    // Stores `value` under `key`, overwriting any previous value.
    virtual Status Put(const std::string& key, const std::string& value) = 0;

    // Reads the value for `key` into `*value`. Returns Status::NotFound if
    // the key is absent or has been deleted.
    virtual Status Get(const std::string& key, std::string* value) = 0;

    // Removes `key`. Writing a tombstone is a no-op if the key is absent.
    virtual Status Delete(const std::string& key) = 0;

    // Forces the active MemTable to be flushed to a new SSTable.
    virtual Status Flush() = 0;

    // Merges all SSTables into a single compacted table, dropping shadowed
    // values and tombstones.
    virtual Status Compact() = 0;

    DB(const DB&) = delete;
    DB& operator=(const DB&) = delete;

protected:
    DB() = default;
};

}  // namespace litelsm
