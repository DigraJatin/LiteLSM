#include "db_impl.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace litelsm {

namespace {
std::string number_to_filename(uint64_t number) {
    std::ostringstream oss;
    oss.width(6);
    oss.fill('0');
    oss << number << ".sst";
    return oss.str();
}
}  // namespace

DBImpl::DBImpl(Options options, std::string path)
    : options_(options), path_(std::move(path)) {}

DBImpl::~DBImpl() {
    std::lock_guard<std::mutex> lock(mutex_);
    wal_.close();
}

std::string DBImpl::sstable_path(uint64_t number) const {
    return (fs::path(path_) / number_to_filename(number)).string();
}

std::string DBImpl::wal_path() const {
    return (fs::path(path_) / "wal.log").string();
}

std::string DBImpl::manifest_path() const {
    return (fs::path(path_) / "MANIFEST").string();
}

Status DBImpl::open() {
    std::error_code ec;
    const bool exists = fs::exists(path_, ec);

    if (exists && options_.error_if_exists) {
        return Status::InvalidArgument("database already exists: " + path_);
    }
    if (!exists) {
        if (!options_.create_if_missing) {
            return Status::InvalidArgument("database does not exist: " + path_);
        }
        if (!fs::create_directories(path_, ec) && ec) {
            return Status::IOError("failed to create database dir: " + ec.message());
        }
    }

    Status s = load_manifest();
    if (!s.ok()) return s;

    // Open each SSTable referenced by the manifest (oldest-first order).
    for (uint64_t number : table_numbers_) {
        auto reader = std::make_unique<SSTableReader>();
        s = reader->open(sstable_path(number));
        if (!s.ok()) return s;
        tables_.push_back(std::move(reader));
        next_file_number_ = std::max(next_file_number_, number + 1);
    }

    // Rebuild the MemTable by replaying any surviving WAL records.
    s = WriteAheadLog::replay(
        wal_path(),
        [this](ValueType type, const std::string& key, const std::string& value) {
            if (type == ValueType::kTombstone) {
                mem_.erase(key);
            } else {
                mem_.put(key, value);
            }
        });
    if (!s.ok()) return s;

    // Reopen the WAL for appending (replayed records remain on disk).
    return wal_.open(wal_path(), options_.sync_writes);
}

Status DBImpl::load_manifest() {
    std::ifstream in(manifest_path());
    if (!in.is_open()) {
        return Status::Ok();  // fresh database
    }
    uint64_t number = 0;
    while (in >> number) {
        table_numbers_.push_back(number);
    }
    return Status::Ok();
}

Status DBImpl::save_manifest_locked() {
    const std::string tmp = manifest_path() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out.is_open()) return Status::IOError("failed to write manifest");
        for (uint64_t number : table_numbers_) {
            out << number << "\n";
        }
        out.flush();
        if (!out) return Status::IOError("failed to flush manifest");
    }
    std::error_code ec;
    fs::rename(tmp, manifest_path(), ec);  // atomic replace
    if (ec) return Status::IOError("failed to commit manifest: " + ec.message());
    return Status::Ok();
}

Status DBImpl::write(ValueType type, const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(mutex_);

    Status s = wal_.append(type, key, value);
    if (!s.ok()) return s;

    if (type == ValueType::kTombstone) {
        mem_.erase(key);
    } else {
        mem_.put(key, value);
    }

    if (mem_.approximate_size() >= options_.memtable_size_bytes) {
        s = flush_locked();
        if (!s.ok()) return s;
        s = maybe_compact_locked();
        if (!s.ok()) return s;
    }
    return Status::Ok();
}

Status DBImpl::Put(const std::string& key, const std::string& value) {
    if (key.empty()) return Status::InvalidArgument("empty key");
    return write(ValueType::kValue, key, value);
}

Status DBImpl::Delete(const std::string& key) {
    if (key.empty()) return Status::InvalidArgument("empty key");
    return write(ValueType::kTombstone, key, std::string{});
}

Status DBImpl::Get(const std::string& key, std::string* value) {
    std::lock_guard<std::mutex> lock(mutex_);

    // 1) Newest data lives in the MemTable.
    MemTable::Entry entry;
    if (mem_.get(key, &entry)) {
        if (entry.type == ValueType::kTombstone) {
            return Status::NotFound(key);
        }
        *value = entry.value;
        return Status::Ok();
    }

    // 2) Scan SSTables newest-to-oldest; first hit wins.
    for (auto it = tables_.rbegin(); it != tables_.rend(); ++it) {
        SSTableReader::LookupResult result;
        Status s = (*it)->get(key, &result);
        if (!s.ok()) return s;
        if (result.found) {
            if (result.type == ValueType::kTombstone) {
                return Status::NotFound(key);
            }
            *value = std::move(result.value);
            return Status::Ok();
        }
    }
    return Status::NotFound(key);
}

Status DBImpl::flush_locked() {
    if (mem_.empty()) return Status::Ok();

    const uint64_t number = next_file_number_++;
    const std::string path = sstable_path(number);

    SSTableWriter writer;
    Status s = writer.open(path);
    if (!s.ok()) return s;

    // MemTable is a std::map, so iteration is already key-sorted.
    for (const auto& [key, entry] : mem_.table()) {
        s = writer.add(key, entry.type, entry.value);
        if (!s.ok()) return s;
    }
    s = writer.finish();
    if (!s.ok()) return s;

    auto reader = std::make_unique<SSTableReader>();
    s = reader->open(path);
    if (!s.ok()) return s;

    tables_.push_back(std::move(reader));
    table_numbers_.push_back(number);

    s = save_manifest_locked();
    if (!s.ok()) return s;

    // The MemTable is now durable as an SSTable: reset it and the WAL.
    mem_.clear();
    wal_.close_and_remove();
    return wal_.open(wal_path(), options_.sync_writes);
}

Status DBImpl::maybe_compact_locked() {
    if (tables_.size() <= options_.compaction_trigger) {
        return Status::Ok();
    }

    // Merge all tables oldest-to-newest into a single map so that newer
    // values overwrite older ones (including tombstones).
    std::map<std::string, std::pair<ValueType, std::string>> merged;
    for (auto& reader : tables_) {
        std::vector<SSTableReader::Record> records;
        Status s = reader->read_all(&records);
        if (!s.ok()) return s;
        for (auto& rec : records) {
            merged[rec.key] = {rec.type, std::move(rec.value)};
        }
    }

    const uint64_t number = next_file_number_++;
    SSTableWriter writer;
    Status s = writer.open(sstable_path(number));
    if (!s.ok()) return s;
    for (const auto& [key, val] : merged) {
        // Tombstones can be dropped during full compaction: there are no
        // older tables left for them to shadow.
        if (val.first == ValueType::kTombstone) continue;
        s = writer.add(key, val.first, val.second);
        if (!s.ok()) return s;
    }
    s = writer.finish();
    if (!s.ok()) return s;

    // Remove old table files from disk.
    const std::vector<uint64_t> old_numbers = table_numbers_;

    tables_.clear();
    table_numbers_.clear();

    auto reader = std::make_unique<SSTableReader>();
    s = reader->open(sstable_path(number));
    if (!s.ok()) return s;
    tables_.push_back(std::move(reader));
    table_numbers_.push_back(number);

    s = save_manifest_locked();
    if (!s.ok()) return s;

    for (uint64_t old : old_numbers) {
        std::error_code ec;
        fs::remove(sstable_path(old), ec);
    }
    return Status::Ok();
}

Status DBImpl::Flush() {
    std::lock_guard<std::mutex> lock(mutex_);
    return flush_locked();
}

Status DBImpl::Compact() {
    std::lock_guard<std::mutex> lock(mutex_);
    Status s = flush_locked();
    if (!s.ok()) return s;
    if (tables_.empty()) return Status::Ok();

    // Force a full merge regardless of the trigger threshold.
    const std::size_t saved_trigger = options_.compaction_trigger;
    options_.compaction_trigger = 0;
    s = maybe_compact_locked();
    options_.compaction_trigger = saved_trigger;
    return s;
}

// ---- Public factory ----

Status DB::Open(const Options& options, const std::string& path, std::unique_ptr<DB>* out) {
    auto db = std::make_unique<DBImpl>(options, path);
    Status s = db->open();
    if (!s.ok()) return s;
    *out = std::move(db);
    return Status::Ok();
}

}  // namespace litelsm
