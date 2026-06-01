#pragma once

#include <cstddef>

namespace litelsm {

// Tunable parameters that control engine behavior.
struct Options {
    // Create the database directory if it does not exist.
    bool create_if_missing = true;

    // Fail Open() if the database directory already exists.
    bool error_if_exists = false;

    // When the active MemTable grows beyond this many bytes it is flushed
    // to a new on-disk SSTable and the write-ahead log is rotated.
    std::size_t memtable_size_bytes = 4 * 1024 * 1024;  // 4 MiB

    // When the number of SSTables exceeds this threshold a background-style
    // compaction is triggered to merge them and reclaim space.
    std::size_t compaction_trigger = 4;

    // fsync the write-ahead log on every write. Safer but slower.
    bool sync_writes = false;
};

}  // namespace litelsm
