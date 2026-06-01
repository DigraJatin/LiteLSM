#include "wal.h"

#include <cstdio>
#include <string_view>

#include "encoding.h"

namespace litelsm {

WriteAheadLog::~WriteAheadLog() {
    close();
}

Status WriteAheadLog::open(const std::string& path, bool sync_writes) {
    close();
    path_ = path;
    sync_writes_ = sync_writes;
    out_.open(path, std::ios::binary | std::ios::app);
    if (!out_.is_open()) {
        return Status::IOError("failed to open WAL: " + path);
    }
    return Status::Ok();
}

Status WriteAheadLog::append(ValueType type,
                             const std::string& key,
                             const std::string& value) {
    if (!out_.is_open()) {
        return Status::IOError("WAL not open");
    }

    // Build the checksummed payload: type + key + value.
    std::string payload;
    payload.push_back(static_cast<char>(type));
    encoding::put_length_prefixed(payload, key);
    encoding::put_length_prefixed(payload, value);

    std::string record;
    encoding::put_fixed32(record, encoding::crc32(payload));
    record.append(payload);

    out_.write(record.data(), static_cast<std::streamsize>(record.size()));
    if (!out_) {
        return Status::IOError("failed to write WAL record");
    }
    out_.flush();
    if (sync_writes_) {
        // flush() pushes to the OS; a real engine would also fsync the fd.
        out_.rdbuf()->pubsync();
    }
    return out_ ? Status::Ok() : Status::IOError("failed to flush WAL");
}

void WriteAheadLog::close() {
    if (out_.is_open()) {
        out_.flush();
        out_.close();
    }
}

Status WriteAheadLog::close_and_remove() {
    close();
    if (!path_.empty()) {
        std::remove(path_.c_str());
    }
    return Status::Ok();
}

Status WriteAheadLog::replay(
    const std::string& path,
    const std::function<void(ValueType, const std::string&, const std::string&)>& apply) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return Status::Ok();  // No log yet: nothing to replay.
    }

    std::string data((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    std::string_view cursor{data};

    while (cursor.size() >= 4) {
        uint32_t stored_crc = 0;
        std::string_view header = cursor;
        if (!encoding::get_fixed32(header, stored_crc)) break;

        // The payload begins right after the CRC. Decode it from a copy of
        // the post-CRC view so we can measure how many bytes it consumed.
        std::string_view payload = header;
        if (payload.empty()) break;

        const auto type = static_cast<ValueType>(static_cast<unsigned char>(payload.front()));
        std::string_view after_type = payload.substr(1);

        std::string_view key_view;
        std::string_view value_view;
        if (!encoding::get_length_prefixed(after_type, key_view)) break;
        if (!encoding::get_length_prefixed(after_type, value_view)) break;

        // Reconstruct exactly the payload bytes that were checksummed.
        const std::size_t payload_len = payload.size() - after_type.size();
        std::string_view checked = payload.substr(0, payload_len);
        if (encoding::crc32(checked) != stored_crc) {
            // Corrupted/torn record: treat as logical end of log.
            break;
        }

        apply(type, std::string(key_view), std::string(value_view));

        // Advance the main cursor past CRC(4) + payload.
        cursor.remove_prefix(4 + payload_len);
    }

    return Status::Ok();
}

}  // namespace litelsm
