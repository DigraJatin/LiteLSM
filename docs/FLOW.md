# LiteLSM Application Flow

This document walks through the runtime flows of the engine using Mermaid
diagrams. GitHub, GitLab and most Markdown viewers render Mermaid natively.
For component responsibilities see [`ARCHITECTURE.md`](ARCHITECTURE.md).

## 1. Opening a database (`DB::Open`)

```mermaid
flowchart TD
    A[DB::Open path, options] --> B{Directory exists?}
    B -- no & create_if_missing --> C[create directory]
    B -- no & !create_if_missing --> E1[return InvalidArgument]
    B -- yes & error_if_exists --> E2[return InvalidArgument]
    B -- yes --> D
    C --> D[load MANIFEST]
    D --> F[open each live SSTable\nload its index into memory]
    F --> G[replay wal.log into MemTable\nstop at first corrupt/torn record]
    G --> H[reopen wal.log for appending]
    H --> I[return Ok with DB handle]
```

## 2. Write path (`Put` / `Delete`)

Both `Put` and `Delete` funnel through the same internal `write()`; a delete is
simply a write of a tombstone record.

```mermaid
sequenceDiagram
    participant App as Caller
    participant DB as DBImpl
    participant WAL as WriteAheadLog
    participant Mem as MemTable

    App->>DB: Put(key, value)  /  Delete(key)
    DB->>DB: lock mutex
    DB->>WAL: append(type, key, value)
    WAL->>WAL: write CRC + payload, flush (fsync if sync_writes)
    WAL-->>DB: Status
    DB->>Mem: put(key,value) / erase(key) [tombstone]
    DB->>DB: MemTable size >= memtable_size_bytes?
    alt threshold reached
        DB->>DB: flush_locked()  (see flow 4)
        DB->>DB: maybe_compact_locked()  (see flow 5)
    end
    DB-->>App: Status::Ok
```

## 3. Read path (`Get`)

```mermaid
flowchart TD
    A[Get key] --> B[lock mutex]
    B --> C{In MemTable?}
    C -- yes, tombstone --> NF[return NotFound]
    C -- yes, value --> OK[return value]
    C -- no --> D[iterate SSTables newest -> oldest]
    D --> E{Binary-search index hit?}
    E -- yes, tombstone --> NF
    E -- yes, value --> OK
    E -- no, more tables --> D
    E -- no, exhausted --> NF
```

The first source that contains the key decides the result, so newer writes and
deletes always shadow older data.

## 4. Flush (MemTable -> SSTable)

Triggered when the MemTable crosses its size threshold, or explicitly via
`DB::Flush()`.

```mermaid
flowchart TD
    A[flush_locked] --> B{MemTable empty?}
    B -- yes --> Z[return Ok]
    B -- no --> C[allocate next file number N]
    C --> D[SSTableWriter: write records in key order\nMemTable is already sorted]
    D --> E[write index block + footer, close file]
    E --> F[open new SSTable reader, append to live set]
    F --> G[append N to MANIFEST, commit atomically]
    G --> H[clear MemTable]
    H --> I[delete old wal.log, start fresh WAL]
    I --> Z
```

## 5. Compaction

Triggered when the number of live SSTables exceeds `compaction_trigger`, or
forced (with a flush first) by `DB::Compact()`.

```mermaid
flowchart TD
    A[maybe_compact_locked] --> B{table count > trigger?}
    B -- no --> Z[return Ok]
    B -- yes --> C[read_all from each SSTable\noldest -> newest into one map]
    C --> D[newer entries overwrite older ones]
    D --> E[write merged SSTable\nskip tombstones - nothing left to shadow]
    E --> F[replace live set with the single new table]
    F --> G[commit MANIFEST atomically]
    G --> H[delete old SSTable files from disk]
    H --> Z
```

## 6. Crash recovery timeline

```mermaid
sequenceDiagram
    participant P as Process (before crash)
    participant Disk
    participant P2 as Process (after restart)

    P->>Disk: append WAL records (durable)
    P->>P: apply to MemTable (volatile)
    Note over P,Disk: CRASH — MemTable lost, WAL survives
    P2->>Disk: DB::Open reads MANIFEST + SSTables
    P2->>Disk: replay wal.log
    Disk-->>P2: valid records (CRC ok) reapplied
    Note over P2: torn final record detected via CRC -> stop replay
    P2->>P2: MemTable rebuilt; engine ready
```
