#include "memtable.h"

namespace litelsm {

void MemTable::apply(const std::string& key, ValueType type, const std::string& value) {
    auto [it, inserted] = table_.try_emplace(key, Entry{type, value});
    if (inserted) {
        // New key: account for key + value bytes plus rough node overhead.
        size_bytes_ += key.size() + value.size() + sizeof(Entry) + 32;
    } else {
        // Overwrite: adjust the running byte count by the value delta.
        size_bytes_ -= it->second.value.size();
        size_bytes_ += value.size();
        it->second.type = type;
        it->second.value = value;
    }
}

void MemTable::put(const std::string& key, const std::string& value) {
    apply(key, ValueType::kValue, value);
}

void MemTable::erase(const std::string& key) {
    apply(key, ValueType::kTombstone, std::string{});
}

bool MemTable::get(const std::string& key, Entry* out) const {
    auto it = table_.find(key);
    if (it == table_.end()) return false;
    *out = it->second;
    return true;
}

void MemTable::clear() {
    table_.clear();
    size_bytes_ = 0;
}

}  // namespace litelsm
