#pragma once

#include <cstdint>
#include <fstream>
#include <functional>
#include <string>

#include "format.h"
#include "litelsm/status.h"

namespace litelsm {

// WriteAheadLog provides crash recovery for the MemTable. Every mutation is
// appended here (and optionally fsync'd) before being applied in memory, so
// an unflushed MemTable can be rebuilt by replaying the log after a restart.
//
// Record layout (all little-endian / varint encoded):
//   [crc32 : fixed32][type : 1 byte][key : len-prefixed][value : len-prefixed]
// The CRC covers the type+key+value payload and is verified on replay to
// detect torn or corrupted trailing records.
class WriteAheadLog {
public:
    WriteAheadLog() = default;
    ~WriteAheadLog();

    WriteAheadLog(const WriteAheadLog&) = delete;
    WriteAheadLog& operator=(const WriteAheadLog&) = delete;

    // Opens `path` for appending, creating it if necessary.
    Status open(const std::string& path, bool sync_writes);

    // Appends a single mutation record and flushes per the sync policy.
    Status append(ValueType type, const std::string& key, const std::string& value);

    // Closes and removes the underlying file (used after a successful flush).
    Status close_and_remove();

    void close();

    // Replays every valid record in `path`, invoking `apply` for each.
    // Stops cleanly at the first corrupted/truncated record (treating it as
    // the end of the log) so that a partial final write does not fail open.
    static Status replay(
        const std::string& path,
        const std::function<void(ValueType, const std::string&, const std::string&)>& apply);

private:
    std::ofstream out_;
    std::string path_;
    bool sync_writes_ = false;
};

}  // namespace litelsm
