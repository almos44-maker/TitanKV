# TitanKV

A persistent key-value storage engine in C++20, built on an LSM-tree design.

## Status

In progress. Implemented and tested:
- Status type and error handling
- POSIX file-system layer (buffered writes, sync, file locking)
- Fixed and varint encoding
- CRC32C checksums with masking

Next: write-ahead log and crash recovery.

## Planned

- Embedded C++ API: Put / Get / Delete / Scan
- Write-ahead log with crash recovery
- MemTable, SSTables, compaction, Bloom filters
- Concurrent access and reproducible benchmarks

## Build

Instructions will be added with the first build setup.

## License

MIT

