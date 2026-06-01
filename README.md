# LiteLSM

An embedded, persistent key-value storage engine written in modern **C++20**,
built on a **Log-Structured Merge tree (LSM-tree)** — the same architecture
behind LevelDB, RocksDB and Cassandra.

LiteLSM is a from-scratch teaching/portfolio implementation that demonstrates
the core mechanics of a real storage engine: durable writes, in-memory
buffering, immutable sorted files, crash recovery and compaction.

## Table of contents

- [Features](#features)
- [Quick start](#quick-start)
- [Architecture](#architecture)
- [Application flow](#application-flow)
- [Public API reference](#public-api-reference)
- [On-disk layout](#on-disk-layout-inside-the-database-directory)
- [Project layout](#project-layout)
- [Building](#building)
- [Running the tests](#running-the-tests)
- [Running the demo](#running-the-demo)
- [Example usage](#example-usage)
- [Further documentation](#further-documentation)
- [Design notes & possible extensions](#design-notes--possible-extensions)
- [License](#license)

## Features

- **Durability** via a CRC-checksummed **Write-Ahead Log (WAL)** with crash recovery on open.
- **In-memory MemTable** write buffer with tombstone deletes.
- **Immutable SSTables** with an in-memory index and **O(log n) binary-search** point lookups.
- **Compaction** that merges SSTables and reclaims space from overwritten/deleted keys.
- **Manifest** with atomic (write-temp-then-rename) updates to track live tables.
- **Thread-safe** public API.
- Clean separation between the **public API** (`include/litelsm`) and the engine internals (`src`).
- Compact, portable **binary encoding** (little-endian fixed ints + LEB128 varints).
- Full **GoogleTest** unit + integration suite.

## Quick start

```bash
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build --output-on-failure   # 27/27 tests
./build/litelsm_demo            # single-config (Ninja/Make)
./build/Release/litelsm_demo   # multi-config (MSVC)
```

## Architecture

LiteLSM is layered: writes always go through the durable WAL before being
buffered in the in-memory MemTable; when the MemTable fills it is flushed into
an immutable SSTable; SSTables are periodically merged by compaction. Reads
consult the newest source first (MemTable), then SSTables newest-to-oldest.

```text
        Put / Delete                         Get
             |                                 |
             v                                 v
   +--------------------+            check MemTable, then
   |  Write-Ahead Log   |  (durable) scan SSTables newest -> oldest
   +--------------------+
             |
             v
   +--------------------+   flush when full   +------------------+
   |     MemTable       |  ---------------->  |  SSTable (NNN)   |
   | (sorted std::map)  |                     |  data + index    |
   +--------------------+                     +------------------+
                                                   |  ...  |
                                          compaction merges many -> one
```

## Application flow

The diagrams below summarize the four core flows. Full, annotated Mermaid
sequence/state diagrams live in [`docs/FLOW.md`](docs/FLOW.md).

### Write path (`Put` / `Delete`)

```text
Put(k,v) / Delete(k)
      |
      v
[1] append record to WAL  ── fsync if Options.sync_writes ──> durable on disk
      |
      v
[2] apply to MemTable (Put = value, Delete = tombstone)
      |
      v
[3] MemTable size >= memtable_size_bytes ?
        |- no  -> return Ok
        |- yes -> flush MemTable to new SSTable, rotate WAL,
                  then compact if table count > compaction_trigger
```

### Read path (`Get`)

```text
Get(k)
  |
  |- found in MemTable?  -> tombstone => NotFound ; value => return value
  |
  |- else scan SSTables newest -> oldest (binary search each index)
  |       first match wins: tombstone => NotFound ; value => return value
  |
  `- no match anywhere -> NotFound
```

### Crash recovery (on `DB::Open`)

```text
Open(path)
  |- read MANIFEST -> open each live SSTable, load its index into memory
  |- replay wal.log -> reapply each valid (CRC-verified) record to MemTable
  |     stop at first torn/corrupt record (treated as logical end of log)
  `- reopen wal.log for appending
```

### Compaction

```text
merge all SSTables (oldest -> newest) into one sorted map
  -> newer values overwrite older ones; tombstones dropped (nothing left to shadow)
  -> write single new SSTable, commit MANIFEST atomically, delete old files
```

## Public API reference

All types live in namespace `litelsm` (headers in `include/litelsm/`).

### `DB` — `include/litelsm/db.h`

| Method | Description |
|--------|-------------|
| `static Status Open(const Options&, const std::string& path, std::unique_ptr<DB>* out)` | Opens or creates a database at `path`; transfers ownership to `*out`. |
| `Status Put(const std::string& key, const std::string& value)` | Inserts or overwrites `key`. Empty keys are rejected. |
| `Status Get(const std::string& key, std::string* value)` | Reads `key`; returns `NotFound` if absent or deleted. |
| `Status Delete(const std::string& key)` | Writes a tombstone for `key`. |
| `Status Flush()` | Forces the active MemTable to an SSTable. |
| `Status Compact()` | Flushes then merges all SSTables into one. |

The handle is thread-safe; concurrent calls are serialized internally.

### `Options` — `include/litelsm/options.h`

| Field | Default | Meaning |
|-------|---------|---------|
| `create_if_missing` | `true` | Create the DB directory if it does not exist. |
| `error_if_exists` | `false` | Fail `Open` if the directory already exists. |
| `memtable_size_bytes` | `4 MiB` | Flush threshold for the active MemTable. |
| `compaction_trigger` | `4` | Compact once the live SSTable count exceeds this. |
| `sync_writes` | `false` | fsync the WAL on every write (safer, slower). |

### `Status` — `include/litelsm/status.h`

A value-based result type (no exceptions on the hot path). Codes: `kOk`,
`kNotFound`, `kCorruption`, `kIOError`, `kInvalidArgument`, `kNotSupported`.
Key methods: `ok()`, `is_not_found()`, `code()`, `message()`, `to_string()`.

### On-disk layout (inside the database directory)

| File          | Purpose                                              |
|---------------|------------------------------------------------------|
| `wal.log`     | Write-ahead log for the active (unflushed) MemTable. |
| `MANIFEST`    | Ordered list of live SSTable file numbers.           |
| `NNNNNN.sst`  | Immutable sorted tables (higher number = newer).     |

### SSTable file format

```text
[ data block:  sorted records  -> type(1) | key(len-prefixed) | value(len-prefixed) ]
[ index block: per-record       -> key(len-prefixed) | offset(fixed64)              ]
[ footer (24 bytes): index_offset(fixed64) | entry_count(fixed64) | magic(fixed64)  ]
```

## Project layout

```text
include/litelsm/   Public API: db.h, options.h, status.h
src/               Engine internals: encoding, memtable, wal, sstable, db_impl
examples/          demo.cpp — end-to-end usage
tests/             GoogleTest unit + integration tests
```

## Building

Requires **CMake >= 3.20** and a **C++20** compiler (MSVC, GCC, or Clang).
GoogleTest is fetched automatically via CMake `FetchContent`.

```bash
cmake -S . -B build
cmake --build build --config Release
```

## Running the tests

```bash
ctest --test-dir build --output-on-failure
```

## Running the demo

```bash
# Windows (MSVC multi-config)
./build/Release/litelsm_demo

# Single-config generators (Make/Ninja)
./build/litelsm_demo
```

## Example usage

```cpp
#include "litelsm/db.h"
using namespace litelsm;

Options options;
options.create_if_missing = true;

std::unique_ptr<DB> db;
DB::Open(options, "my_data", &db);

db->Put("name", "alice");

std::string value;
if (db->Get("name", &value).ok()) {
    // value == "alice"
}

db->Delete("name");
db->Compact();
```

## Further documentation

| Document | Contents |
|----------|----------|
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | Component responsibilities, data structures, threading and durability model. |
| [`docs/FLOW.md`](docs/FLOW.md) | Annotated Mermaid diagrams for the write, read, recovery and compaction flows. |
| [`docs/FILE_FORMATS.md`](docs/FILE_FORMATS.md) | Byte-level layouts of the WAL, SSTable and MANIFEST, plus the encoding primitives. |

## Design notes & possible extensions

This is intentionally a focused core. Natural next steps that map to common
production features:

- **Skip-list MemTable** for lock-free concurrent reads/writes.
- **Bloom filters** per SSTable to skip tables that cannot contain a key.
- **Block-based SSTables** with a sparse index + block cache (instead of a full key index).
- **Leveled compaction** (L0/L1/.../Ln) instead of full-merge compaction.
- **Snapshots / MVCC** via per-record sequence numbers.
- **Range scans / iterators** with a merging iterator across MemTable + SSTables.
- **Background compaction thread** instead of inline compaction.

## License

MIT
