# LiteLSM Architecture

This document explains how LiteLSM is structured internally: the components,
the data structures they use, and the durability and threading model. For
step-by-step runtime flows see [`FLOW.md`](FLOW.md); for exact byte layouts see
[`FILE_FORMATS.md`](FILE_FORMATS.md).

## Overview

LiteLSM is a **Log-Structured Merge tree (LSM-tree)**. The central idea is to
turn random writes into sequential ones:

1. Every mutation is appended to a **Write-Ahead Log (WAL)** for durability.
2. The mutation is then buffered in an in-memory, sorted **MemTable**.
3. When the MemTable is full it is written out, in one sequential pass, as an
   immutable **SSTable** (Sorted String Table).
4. Over time many SSTables accumulate; **compaction** merges them back into
   fewer, larger tables, discarding overwritten values and deleted keys.

Reads check data sources from newest to oldest and return the first match,
which guarantees the most recent write always wins.

## Component map

| Component | Header / Source | Responsibility |
|-----------|-----------------|----------------|
| Public API | `include/litelsm/db.h` | Abstract `DB` interface + `DB::Open` factory. |
| Options | `include/litelsm/options.h` | Tunable knobs (flush threshold, sync, etc.). |
| Status | `include/litelsm/status.h` | Value-based error type (no hot-path exceptions). |
| Engine | `src/db_impl.{h,cpp}` | `DBImpl`: orchestrates WAL + MemTable + SSTables + manifest. |
| MemTable | `src/memtable.{h,cpp}` | In-memory sorted write buffer with tombstones. |
| WAL | `src/wal.{h,cpp}` | Append-only, CRC-checksummed log + replay. |
| SSTable | `src/sstable.{h,cpp}` | Immutable sorted file writer/reader with index. |
| Encoding | `src/encoding.{h,cpp}` | varint/fixed int, length-prefix, CRC-32 primitives. |
| Record vocab | `src/format.h` | `ValueType` (`kValue` / `kTombstone`). |

## Data structures

### MemTable

- Backed by `std::map<std::string, Entry>`, where `Entry = {ValueType, value}`.
- `std::map` keeps keys **sorted**, so flushing to an SSTable is a single
  in-order traversal — no extra sort needed.
- Tracks an approximate byte footprint to decide when to flush.
- A deletion is stored as a **tombstone** entry rather than removing the key,
  so it can shadow older values living in SSTables.
- *Production note:* real engines use a concurrent **skip list** here to allow
  lock-free reads during writes. `std::map` is chosen for clarity.

### SSTable

- Immutable once written. Three sections: a **data block** of sorted records,
  an **index block** (one `{key, offset}` per record), and a fixed **footer**.
- On open, the reader loads the **entire index into memory** and answers point
  lookups with `std::lower_bound` — **O(log n)** binary search, then a single
  seek+read for the matched record.
- *Production note:* real engines store a **sparse** index over data *blocks*
  (not per key) plus a block cache and per-table Bloom filters.

### Manifest

- A plain text file listing the live SSTable file numbers in creation order.
- Updated atomically: write `MANIFEST.tmp`, then `rename` over `MANIFEST`, so a
  crash mid-update never leaves a half-written manifest.

## Durability model

- **WAL first:** `Put`/`Delete` append to the WAL *before* touching the
  MemTable. If `Options.sync_writes` is set, the log is flushed to the OS each
  write (a real engine would also `fsync` the file descriptor).
- **Recovery on open:** the WAL is replayed to rebuild the MemTable. Each record
  carries a CRC-32; replay stops at the first record that fails its checksum or
  is truncated, treating it as the logical end of the log. This tolerates a
  partial final write from a crash.
- **Flush is a commit point:** once the MemTable is durably written as an
  SSTable and the manifest is updated, the old WAL is removed and a fresh one
  started. The data now lives in the SSTable instead of the log.

## Read precedence

For a `Get(key)` the engine consults sources newest → oldest:

1. **MemTable** — most recent writes. A tombstone here means `NotFound`.
2. **SSTables**, newest file number to oldest. The first table that contains the
   key wins; a tombstone result short-circuits to `NotFound`.

This ordering is what makes overwrites and deletes correct across the tiers.

## Threading model

- `DBImpl` holds a single `std::mutex` guarding all public operations, so the
  handle is safe to share across threads.
- Flush and compaction currently run **inline** on the calling thread while the
  lock is held. A natural extension is to move them to a background thread and
  use an immutable "frozen" MemTable so writes can continue during a flush.

## Compaction strategy

- LiteLSM performs **full compaction**: all SSTables are merged (oldest → newest)
  into a single `std::map`, so newer values overwrite older ones. Tombstones are
  dropped entirely because, after a full merge, there are no older tables left
  for them to shadow.
- Triggered automatically when the live SSTable count exceeds
  `Options.compaction_trigger`, or explicitly via `DB::Compact()`.
- *Production note:* real engines use **leveled** or **tiered** compaction to
  bound write amplification instead of rewriting everything at once.

## Error handling philosophy

All fallible operations return a `Status` by value. This avoids exceptions on
the hot path, makes error propagation explicit, and mirrors the convention used
by LevelDB/RocksDB. Callers check `status.ok()` (or `is_not_found()`).
