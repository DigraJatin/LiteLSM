# LiteLSM File Formats

This document specifies the exact byte layouts LiteLSM writes to disk, plus the
low-level encoding primitives they are built from. All formats are implemented
in `src/encoding.{h,cpp}`, `src/wal.cpp` and `src/sstable.cpp`.

## Encoding primitives (`src/encoding.cpp`)

All multi-byte fixed integers are **little-endian** for cross-architecture
portability. Variable-length integers use **LEB128-style varints**.

| Primitive | Encoding |
|-----------|----------|
| `fixed32` | 4 bytes, little-endian. |
| `fixed64` | 8 bytes, little-endian. |
| `varint64` | base-128: 7 data bits per byte, high bit = "more bytes follow" (1–10 bytes). |
| length-prefixed | `varint64` length, then that many raw bytes. |
| `crc32` | IEEE 802.3 CRC-32 (polynomial `0xEDB88320`), table-driven. |

### Varint example

```text
value 300  = 0b100101100
  -> low 7 bits  = 0101100, more=1 -> byte 0xAC
  -> next 7 bits = 0000010, more=0 -> byte 0x02
encoded: AC 02   (2 bytes)
```

## Write-Ahead Log (`wal.log`)

An append-only sequence of records. Each record is independently checksummed so
a torn trailing write (from a crash) is detected and treated as end-of-log.

```text
WAL record:
+-----------------+----------------------------------------------+
| crc32 (fixed32) | payload (the bytes the CRC is computed over) |
+-----------------+----------------------------------------------+

payload:
+-------------+------------------------+--------------------------+
| type (1 B)  | key (length-prefixed)  | value (length-prefixed)  |
+-------------+------------------------+--------------------------+

type: 0 = value (Put), 1 = tombstone (Delete; value length is 0)
```

**Replay rule:** read `crc32`, decode the payload, recompute the CRC over the
exact payload bytes consumed, and compare. On mismatch (or insufficient bytes)
replay stops — earlier records are kept, the partial record is discarded.

## SSTable (`NNNNNN.sst`)

Immutable, written once by `SSTableWriter`, read randomly by `SSTableReader`.
Records in the data block are stored in **ascending key order**.

```text
+=================================================================+
| DATA BLOCK                                                      |
|   record_0 | record_1 | ... | record_{n-1}   (sorted by key)    |
|   record = [type:1][key:len-prefixed][value:len-prefixed]       |
+=================================================================+
| INDEX BLOCK                                                     |
|   entry_0 | entry_1 | ... | entry_{n-1}                         |
|   entry  = [key:len-prefixed][offset:fixed64]                   |
|   offset = byte position of the matching record in DATA BLOCK   |
+=================================================================+
| FOOTER (exactly 24 bytes)                                       |
|   [index_offset:fixed64][entry_count:fixed64][magic:fixed64]    |
+=================================================================+
```

- `magic` = `0x4C49544C534D0001`. A mismatch on open is reported as
  `Status::Corruption`, guarding against truncated or foreign files.
- **Open:** seek to `end - 24`, read the footer, verify the magic, then read the
  index block (`[index_offset, end-24)`) fully into memory.
- **Lookup:** binary-search the in-memory index for the key, seek to the
  record's `offset`, and read the single record. → **O(log n)** comparisons plus
  one read.

### Why the index has one entry per record

This keeps the reader simple and lookups exact. Production engines instead use a
*sparse* index over fixed-size data **blocks** (e.g. one index entry per 4 KiB),
trading a short in-block scan for a much smaller in-memory index. See the
extensions list in the [README](../README.md#design-notes--possible-extensions).

## MANIFEST

A small UTF-8 text file: the live SSTable file numbers, one per line, in
creation order (oldest first). Example:

```text
1
2
5
```

**Atomic updates:** the engine writes `MANIFEST.tmp` and then `rename`s it over
`MANIFEST`. `rename` is atomic on the same volume, so a crash never leaves a
partially written manifest — the database always sees either the old or the new
complete list.

## File naming

| Pattern | Example | Notes |
|---------|---------|-------|
| `wal.log` | `wal.log` | One active log; removed and recreated on flush. |
| `MANIFEST` | `MANIFEST` | Live SSTable list. |
| `NNNNNN.sst` | `000005.sst` | 6-digit zero-padded file number; higher = newer. |
