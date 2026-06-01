#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "format.h"
#include "litelsm/status.h"

namespace litelsm {

// On-disk file format produced by SSTableWriter and consumed by SSTableReader.
//
//   +---------------------------------------------------------------+
//   | Data block:  sequence of records, sorted by key               |
//   |   record = [type:1][key:len-prefixed][value:len-prefixed]     |
//   +---------------------------------------------------------------+
//   | Index block: one entry per record                             |
//   |   entry  = [key:len-prefixed][offset:fixed64]                 |
//   +---------------------------------------------------------------+
//   | Footer (fixed 24 bytes):                                      |
//   |   [index_offset:fixed64][entry_count:fixed64][magic:fixed64]  |
//   +---------------------------------------------------------------+
//
// SSTables are immutable once written. The full index is loaded into memory
// on open, enabling O(log n) point lookups via binary search.

inline constexpr uint64_t kSSTableMagic = 0x4C49544C534D0001ULL;  // "LITLSM\0\1"
inline constexpr std::size_t kFooterSize = 24;

// Streams sorted records into a new SSTable file.
class SSTableWriter {
public:
    Status open(const std::string& path);

    // Records MUST be added in ascending key order.
    Status add(const std::string& key, ValueType type, const std::string& value);

    // Writes the index block and footer, then closes the file.
    Status finish();

private:
    std::ofstream out_;
    std::string path_;
    uint64_t offset_ = 0;
    struct IndexEntry {
        std::string key;
        uint64_t offset;
    };
    std::vector<IndexEntry> index_;
};

// Random-access reader over an immutable SSTable.
class SSTableReader {
public:
    struct LookupResult {
        bool found = false;
        ValueType type = ValueType::kValue;
        std::string value;
    };

    // Loads the footer and full index into memory.
    Status open(const std::string& path);

    // Binary-searches the index for `key`.
    Status get(const std::string& key, LookupResult* out) const;

    // Ordered key/value records for compaction (loads the data block).
    struct Record {
        std::string key;
        ValueType type;
        std::string value;
    };
    Status read_all(std::vector<Record>* out) const;

    [[nodiscard]] const std::string& path() const noexcept { return path_; }

private:
    Status read_record_at(uint64_t offset, Record* out) const;

    std::string path_;
    struct IndexEntry {
        std::string key;
        uint64_t offset;
    };
    std::vector<IndexEntry> index_;
    uint64_t index_offset_ = 0;
};

}  // namespace litelsm
