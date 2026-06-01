#pragma once

#include <cstdint>

// Shared on-disk/in-memory record vocabulary used across the WAL, MemTable
// and SSTable subsystems.
namespace litelsm {

// Distinguishes a live key/value pair from a deletion marker (tombstone).
// Tombstones must be retained until compaction so that a delete can shadow
// older values living in lower SSTables.
enum class ValueType : uint8_t {
    kValue = 0,
    kTombstone = 1,
};

}  // namespace litelsm
