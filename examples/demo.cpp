#include <iostream>
#include <memory>
#include <string>

#include "litelsm/db.h"

using litelsm::DB;
using litelsm::Options;
using litelsm::Status;

namespace {
void check(const Status& s, const char* what) {
    if (!s.ok()) {
        std::cerr << what << " failed: " << s.to_string() << "\n";
        std::exit(1);
    }
}
}  // namespace

int main() {
    Options options;
    options.create_if_missing = true;
    // Use a tiny MemTable so the demo exercises flushing and compaction.
    options.memtable_size_bytes = 1024;
    options.compaction_trigger = 2;

    std::unique_ptr<DB> db;
    check(DB::Open(options, "litelsm_demo_data", &db), "Open");

    std::cout << "Writing 1,000 key/value pairs...\n";
    for (int i = 0; i < 1000; ++i) {
        const std::string key = "user:" + std::to_string(i);
        const std::string value = "profile-payload-number-" + std::to_string(i);
        check(db->Put(key, value), "Put");
    }

    std::string value;
    check(db->Get("user:42", &value), "Get");
    std::cout << "user:42 -> " << value << "\n";

    check(db->Delete("user:42"), "Delete");
    Status s = db->Get("user:42", &value);
    std::cout << "after delete, user:42 -> " << s.to_string() << "\n";

    std::cout << "Compacting...\n";
    check(db->Compact(), "Compact");

    check(db->Get("user:999", &value), "Get");
    std::cout << "user:999 -> " << value << "\n";

    s = db->Get("user:42", &value);
    std::cout << "user:42 after compaction -> " << s.to_string() << "\n";

    std::cout << "Demo complete. Data persisted in ./litelsm_demo_data\n";
    return 0;
}
