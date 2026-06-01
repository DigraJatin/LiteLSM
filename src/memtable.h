#pragma once

#include <cstddef>
#include <map>
#include <string>

#include "format.h"

namespace litelsm {

// MemTable is the in-memory write buffer at the top of the LSM hierarchy.
// Writes land here (after being durably logged in the WAL) and are kept
// sorted by key so the table can be flushed into an SSTable in a single
// linear pass. A std::map provides ordered iteration and logarithmic lookup;
// a production engine would use a concurrent skip list instead.
class MemTable {
public:
    struct Entry {
        ValueType type = ValueType::kValue;
        std::string value;
    };

    // Inserts or overwrites a live value for `key`.
    void put(const std::string& key, const std::string& value);

    // Inserts a tombstone for `key`.
    void erase(const std::string& key);

    // Looks up `key`. Returns true if an entry exists (live or tombstone),
    // writing the entry into `*out`. A tombstone result means the caller
    // must report NotFound without consulting older tables.
    bool get(const std::string& key, Entry* out) const;

    // Approximate heap footprint, used to decide when to flush.
    [[nodiscard]] std::size_t approximate_size() const noexcept { return size_bytes_; }

    [[nodiscard]] bool empty() const noexcept { return table_.empty(); }
    [[nodiscard]] std::size_t count() const noexcept { return table_.size(); }

    // Ordered access for flushing to an SSTable.
    using Table = std::map<std::string, Entry>;
    [[nodiscard]] const Table& table() const noexcept { return table_; }

    void clear();

private:
    void apply(const std::string& key, ValueType type, const std::string& value);

    Table table_;
    std::size_t size_bytes_ = 0;
};

}  // namespace litelsm
