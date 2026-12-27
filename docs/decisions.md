# Architecture Decision Records

Each record explains one decision: the context, the options considered, what was decided and what it costs. Records are never deleted; a changed decision gets a new record that supersedes the old one.

---

## ADR-001: Opening a database returns a Status and a `unique_ptr<DB>`

**Status:** Accepted (2026-12-06)

**Context.** Opening a database can fail: the directory may be locked by another process, recovery may find corruption, or the disk may return an I/O error. The caller must learn about the failure and must never receive a half-built object.

**Options.**

1. A public constructor, plus an explicit `Close()`.
2. A static factory: `static Status DB::Open(const Options&, const std::string& path, std::unique_ptr<DB>* db)`, with closing done in the destructor.

**Decision.** Option 2.

**Rationale.**

- `Open` can fail and report it through `Status`, with no exceptions. The user gets either a valid object or an error, never a partial one. A constructor cannot return a value.
- `unique_ptr` makes ownership explicit: one owner, and the object is released when the owner is done with it.
- The destructor performs a clean shutdown: it waits for background compaction, closes files and releases the `LOCK`.

**Consequences.**

- A destructor cannot return a `Status`, so errors during shutdown cannot be reported. This is acceptable: every acknowledged write is already in the write-ahead log, so a failed shutdown loses nothing; the next `Open` recovers.
- A crash (segfault, `kill -9`, power loss) runs no destructor at all. Correctness after a crash depends on recovery, never on the destructor.

---

## ADR-002: `DB` is an abstract interface; the implementation is hidden

**Status:** Accepted (2026-12-06)

**Context.** The public header is a contract with users. Implementation details in it would leak internal types, slow down user builds and make every internal change a breaking change.

**Options.**

1. One concrete `DB` class in the public header.
2. An abstract `DB` class (pure virtual methods only) in `include/titankv/`, implemented by `DBImpl` in `src/db/`.

**Decision.** Option 2. `DB` is also non-copyable.

**Rationale.**

- The public header stays clean: no implementation details, no internal includes.
- Users never see `DBImpl`, so internals can change freely.
- Tests can substitute another implementation behind the same interface.
- Copying a database handle has no sensible meaning (two owners of one locked directory), so it is forbidden at compile time.

**Consequences.**

- Each call goes through a virtual dispatch. The cost is negligible next to the work a storage operation does.

---

## ADR-003: `Get` returns a `Status` and writes the value to an out-parameter

**Status:** Accepted (2026-12-06)

**Context.** `Get` has three outcomes: the key exists, the key does not exist, or an error occurred (for example a disk read failed). `std::optional` can express only the first two. `std::expected` would fit, but it is C++23 and the project targets C++20.

**Options.**

1. `std::optional<std::string> Get(key)`: cannot report I/O errors.
2. `Status Get(const ReadOptions&, std::string_view key, std::string* value)`.
3. A custom `Result<std::string>` type.

**Decision.** Option 2.

**Rationale.**

- It is readable for the user and consistent with the rest of the project: every operation returns a `Status`.
- "Not found" is a `Status` code (`NotFound`), so all three outcomes are covered without a new type.
- It avoids writing and maintaining a custom `Result` type.

**Consequences.**

- `value` must not be null. On any non-OK status, `*value` is left unchanged.
- The caller must check the `Status` before using the value.

---

## ADR-004: Per-call options structs

**Status:** Accepted (2026-12-06)

**Context.** Operations will gain settings over time (sync behavior, cache control, snapshots). Adding parameters to method signatures would break every caller.

**Decision.** Three structs: `Options` (per database: size limits, `create_if_missing`), `WriteOptions` (per write: `sync`) and `ReadOptions` (per read: later `fill_cache` and snapshots).

**Consequences.** New settings are new fields with defaults. Method signatures stay stable and user code keeps compiling.

---

## ADR-005: Durability default is `sync = true`

**Status:** Accepted (2026-12-06)

**Context.** `write()` only reaches the operating system's page cache. Only `fsync()` makes data survive a power loss, and it costs from a fraction of a millisecond to several milliseconds per call.

**Options.** Default `sync = true` (safe, slower), or default `sync = false` (fast, recent writes can be lost on power loss). LevelDB and RocksDB default to `false`; PostgreSQL defaults to safe commits.

**Decision.** Default `sync = true`, with `sync = false` available per write.

**Rationale.** A storage engine should be safe unless the user explicitly chooses speed. The trade-off is documented in `spec.md`.

**Consequences.** Single-threaded write throughput is limited by `fsync` latency. Group commit (one `fsync` for several concurrent writers) is planned to recover most of the throughput.

---

## ADR-006: Scans use a forward-only `Iterator` pinned to a Version

**Status:** Accepted (2026-12-06)

**Context.** A range can hold millions of keys, and a user may stop after a few. Compaction may delete the files an open scan is reading.

**Options.** Return a `std::vector` (all results in memory), call a callback per entry (the engine controls the loop), or return an `Iterator` object.

**Decision.** An `Iterator` with `Seek`, `SeekToFirst`, `Next`, `Valid`, `key`, `value` and `status`. Forward-only in Level 1.

**Rationale.**

- Lazy: entries are produced one at a time, with constant memory.
- The user controls the loop: stop at any point, seek elsewhere.
- Internal iterators (MemTable, SSTable, merging) share the same interface and compose; callbacks do not.
- Each iterator holds a reference-counted Version (the set of live SSTables when it was created). Compaction installs a new Version instead of changing the old one, and a file is deleted only when no Version references it. A scan therefore sees a consistent view from start to end.

**Consequences.**

- `key()` and `value()` return views that are invalid after `Next()`; callers copy what they need to keep.
- A long-lived iterator delays deletion of obsolete files and holds disk space. Users should close iterators promptly.
- Backward iteration (`Prev`) is future work: switching direction in a merging iterator is complex, and reverse scans are rare.

---

## ADR-007: One process per database, enforced with `flock()`

**Status:** Accepted (2026-12-06)

**Context.** A second process reading the same directory would not see the first process's MemTable, and the first process's compaction could delete files the second is reading.

**Options.** Allow concurrent readers, check for the existence of a `LOCK` file, or hold an `flock()` on a `LOCK` file.

**Decision.** Only one process may open a database. `Open` takes an exclusive `flock()` on `LOCK` and fails if it is held.

**Rationale.** The kernel holds the lock on the open file descriptor and releases it automatically when the process exits or crashes. A plain existence check would leave a stale `LOCK` after a crash and require manual cleanup.

**Consequences.** Multi-process access needs a server in front of the engine (Level 2).

---

## ADR-008: The WAL is written in 32 KiB blocks

**Status:** Accepted (2026-12-27)

**Context.** In a plain stream of records, a corrupted length field in the middle of the file hides where the next record starts, so everything after it is lost. Worse, if that length points past the end of the file, it looks exactly like a torn tail after a crash, and recovery would truncate valid records without saying anything.

**Options.** A plain stream; a plain stream with a separate checksum on each header; or fixed-size blocks.

**Decision.** I chose the LevelDB block model of 32 KiB per block. Every block starts with a fresh record header, so a corrupted length can never reach past its own block and is never mistaken for a torn tail. When the reader finds a problem, it reports where and why: unmatched CRC, unreasonable length, or broken tail.

Each record header is `[masked crc32c 4B][length 2B][type 1B]`. When the space left in a block is reached, the entry is divided into FIRST, MIDDLE and LAST; otherwise it is FULL. If fewer than 7 bytes remain in a block, they are zero-filled.

**Taken from LevelDB:** the blocks, the fragment types, the record header and the masked CRC.

**My additions:**

- A file header, stored as the first record of every WAL (type `kFileHeader`). It checks whether a file is not a WAL (magic value), includes a version so the engine knows how to read old files after an update, and holds the log number, which assures the file is the one the Manifest expects. As a regular record it gets the same CRC and read path for free.
- Corruption in the middle of the file fails `Open` with `Corruption`, as `spec.md` requires. LevelDB, by default, drops the bad record and continues.
- The block size is a named constant that tests can lower, so records spanning several blocks are tested with small inputs.

**Consequences.** More code than a plain stream (splitting in the writer, joining in the reader), 7 bytes per fragment and at most 6 bytes of padding per block. A torn tail can still happen after a crash; it is detected and truncated.

---

## Open decisions

| ID | Decision | Notes |
| --- | --- | --- |
| ADR-009 | MemTable structure: `std::map` vs skip list | Start with `std::map`; a skip list allows concurrent readers with one writer |
| ADR-010 | SSTable file format | Data blocks, filter block, index block, footer; block size |
| ADR-011 | Block cache eviction | LRU with a "do not fill cache" read option; LRU-K only if measurements show scan pollution |
| ADR-012 | Networking: POSIX sockets vs Asio; thread-per-connection vs event-driven | Level 2 |
| ADR-013 | Replication consistency: synchronous vs asynchronous | Level 2 |
