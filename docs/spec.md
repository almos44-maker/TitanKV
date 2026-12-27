# TitanKV Specification

Version 1.0 (Level 1: embedded storage engine)

This document defines what TitanKV promises to its users. It describes behavior, not implementation. Implementation details live in `architecture.md`; decisions and their reasoning live in `decisions.md`.

## 1. Scope

TitanKV Level 1 is an embedded C++20 library. A program links it and opens a database stored in a directory on local disk.

In scope:

- Persistent key-value storage with crash recovery
- Point operations: Put, Get, Delete
- Ordered range scans
- Thread-safe access from multiple threads in one process

Out of scope for Level 1:

- SQL, tables, secondary indexes
- Multi-key transactions
- Network access (planned for Level 2)
- Replication (planned for Level 2)
- Repair of corrupted databases (planned as a separate tool)

## 2. Data model

- Keys and values are arbitrary byte sequences.
- An empty value is valid and different from a missing key. `Get` on a key that holds an empty value succeeds and returns an empty value; `Get` on a missing key returns `NotFound`.
- Keys are ordered by byte-wise lexicographic comparison. Scans return keys in this order.

## 3. Operations

| Operation | Behavior |
| --- | --- |
| Open | Opens or creates a database in a directory. Runs recovery before returning. |
| Put | Stores a value under a key. Overwrites any existing value. |
| Get | Returns the newest value for a key, or `NotFound`. |
| Delete | Removes a key. Deleting a missing key succeeds. |
| Scan | Returns all live keys in a range, in key order. Deleted keys never appear. |

Exact signatures are defined in `api-spec.md`.

## 4. Limits

| Item | Default limit | Reason |
| --- | --- | --- |
| Key size | 4 KiB | Keys are stored in indexes and Bloom filters and compared on every lookup, so they must stay small. 4 KiB fits in one data block. |
| Value size | 1 MiB | Much smaller than the MemTable, so one MemTable holds many records. Large blobs belong in a file store, not a KV engine. |
| MemTable size | 4 MiB | Soft limit: the MemTable is switched after an insert crosses it. |

Limits are configurable in `Options`. A Put that exceeds a limit fails with `InvalidArgument` and changes nothing.

## 5. Guarantees

### Durability

- `sync = true` is the default. After `Put` or `Delete` returns OK with `sync = true`, the change survives a process crash, a kernel crash and a power loss.
- With `sync = false`, a write that returned OK survives a process crash. It may be lost on a power loss or kernel crash, because it may still be in the operating system's page cache.
- A write that did not return OK may or may not be applied after a crash.

### Atomicity

- Each Put and Delete is atomic. After recovery, a change is either fully applied or not applied at all. A partially written change is never visible.

### Recovery

- After a crash, `Open` restores every write that the durability rules above say must survive, in the order the writes were applied.
- Recovery is idempotent: a crash during recovery followed by another `Open` produces the same result.

### Consistency

- Within one process, a `Get` or `Scan` that starts after a write returned OK sees that write.

## 6. Concurrency

- Only one process may open a database directory at a time. TitanKV enforces this with a `LOCK` file held by `flock()`. The kernel releases the lock automatically if the process dies, so a crash never leaves the database locked.
- Within that process, the database object is safe to use from multiple threads.

## 7. Failure handling

- An incomplete record at the end of the write-ahead log is an unfinished write that was never acknowledged. Recovery discards it and continues.
- A damaged record in the middle of the log, or a damaged data file, is corruption. `Open` fails with `Corruption`. TitanKV never discards data silently.
- All errors are reported through `Status`. Error codes: `OK`, `NotFound`, `InvalidArgument`, `IOError`, `Corruption`.

## 8. Future work

- Group commit, to amortize `fsync` across concurrent writers
- Snapshots (reads at a fixed point in time)
- Repair tool for corrupted databases
- Level 2: TCP server and replication
