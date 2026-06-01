#include "sstable.h"

#include <algorithm>
#include <iterator>
#include <string_view>

#include "encoding.h"

namespace litelsm {

// ---------------- SSTableWriter ----------------

Status SSTableWriter::open(const std::string& path) {
    path_ = path;
    out_.open(path, std::ios::binary | std::ios::trunc);
    if (!out_.is_open()) {
        return Status::IOError("failed to create SSTable: " + path);
    }
    offset_ = 0;
    index_.clear();
    return Status::Ok();
}

Status SSTableWriter::add(const std::string& key, ValueType type, const std::string& value) {
    if (!out_.is_open()) return Status::IOError("SSTable writer not open");

    std::string record;
    record.push_back(static_cast<char>(type));
    encoding::put_length_prefixed(record, key);
    encoding::put_length_prefixed(record, value);

    index_.push_back(IndexEntry{key, offset_});

    out_.write(record.data(), static_cast<std::streamsize>(record.size()));
    if (!out_) return Status::IOError("failed to write SSTable record");
    offset_ += record.size();
    return Status::Ok();
}

Status SSTableWriter::finish() {
    if (!out_.is_open()) return Status::IOError("SSTable writer not open");

    const uint64_t index_offset = offset_;

    std::string index_block;
    for (const auto& e : index_) {
        encoding::put_length_prefixed(index_block, e.key);
        encoding::put_fixed64(index_block, e.offset);
    }
    out_.write(index_block.data(), static_cast<std::streamsize>(index_block.size()));

    std::string footer;
    encoding::put_fixed64(footer, index_offset);
    encoding::put_fixed64(footer, static_cast<uint64_t>(index_.size()));
    encoding::put_fixed64(footer, kSSTableMagic);
    out_.write(footer.data(), static_cast<std::streamsize>(footer.size()));

    out_.flush();
    if (!out_) return Status::IOError("failed to finalize SSTable");
    out_.close();
    return Status::Ok();
}

// ---------------- SSTableReader ----------------

Status SSTableReader::open(const std::string& path) {
    path_ = path;
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return Status::IOError("failed to open SSTable: " + path);

    in.seekg(0, std::ios::end);
    const auto file_size = static_cast<uint64_t>(in.tellg());
    if (file_size < kFooterSize) {
        return Status::Corruption("SSTable smaller than footer: " + path);
    }

    // Read and validate the footer.
    in.seekg(static_cast<std::streamoff>(file_size - kFooterSize), std::ios::beg);
    std::string footer(kFooterSize, '\0');
    in.read(footer.data(), kFooterSize);
    if (!in) return Status::IOError("failed to read SSTable footer");

    std::string_view fview{footer};
    uint64_t entry_count = 0;
    uint64_t magic = 0;
    if (!encoding::get_fixed64(fview, index_offset_) ||
        !encoding::get_fixed64(fview, entry_count) ||
        !encoding::get_fixed64(fview, magic)) {
        return Status::Corruption("malformed SSTable footer");
    }
    if (magic != kSSTableMagic) {
        return Status::Corruption("bad SSTable magic: " + path);
    }

    // Read the whole index block into memory.
    const uint64_t index_size = file_size - kFooterSize - index_offset_;
    std::string index_block(index_size, '\0');
    in.seekg(static_cast<std::streamoff>(index_offset_), std::ios::beg);
    in.read(index_block.data(), static_cast<std::streamsize>(index_size));
    if (!in) return Status::IOError("failed to read SSTable index");

    std::string_view iview{index_block};
    index_.clear();
    index_.reserve(entry_count);
    for (uint64_t i = 0; i < entry_count; ++i) {
        std::string_view key_view;
        uint64_t off = 0;
        if (!encoding::get_length_prefixed(iview, key_view) ||
            !encoding::get_fixed64(iview, off)) {
            return Status::Corruption("malformed SSTable index entry");
        }
        index_.push_back(IndexEntry{std::string(key_view), off});
    }
    return Status::Ok();
}

Status SSTableReader::read_record_at(uint64_t offset, Record* out) const {
    std::ifstream in(path_, std::ios::binary);
    if (!in.is_open()) return Status::IOError("failed to reopen SSTable: " + path_);

    in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);

    // The record length is not stored explicitly; read a bounded chunk that
    // is guaranteed to contain the full record (up to the index block).
    const uint64_t max_len = index_offset_ - offset;
    std::string buf(max_len, '\0');
    in.read(buf.data(), static_cast<std::streamsize>(max_len));
    const auto got = static_cast<std::size_t>(in.gcount());
    buf.resize(got);

    std::string_view view{buf};
    if (view.empty()) return Status::Corruption("empty SSTable record");

    out->type = static_cast<ValueType>(static_cast<unsigned char>(view.front()));
    view.remove_prefix(1);

    std::string_view key_view;
    std::string_view value_view;
    if (!encoding::get_length_prefixed(view, key_view) ||
        !encoding::get_length_prefixed(view, value_view)) {
        return Status::Corruption("malformed SSTable record");
    }
    out->key.assign(key_view);
    out->value.assign(value_view);
    return Status::Ok();
}

Status SSTableReader::get(const std::string& key, LookupResult* out) const {
    out->found = false;

    // Binary search the in-memory index by key.
    auto it = std::lower_bound(
        index_.begin(), index_.end(), key,
        [](const IndexEntry& entry, const std::string& target) {
            return entry.key < target;
        });
    if (it == index_.end() || it->key != key) {
        return Status::Ok();  // not present in this table
    }

    Record rec;
    Status s = read_record_at(it->offset, &rec);
    if (!s.ok()) return s;

    out->found = true;
    out->type = rec.type;
    out->value = std::move(rec.value);
    return Status::Ok();
}

Status SSTableReader::read_all(std::vector<Record>* out) const {
    out->clear();
    out->reserve(index_.size());
    for (const auto& e : index_) {
        Record rec;
        Status s = read_record_at(e.offset, &rec);
        if (!s.ok()) return s;
        out->push_back(std::move(rec));
    }
    return Status::Ok();
}

}  // namespace litelsm
