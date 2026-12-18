#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "titankv/status.h"

namespace titankv {

// Append only file for WAL, SSTable creation and manifest
// needs external synchorizaion for it to be thread-safe.
// After any method returns a non OK status, the file contents are unspecified.
// Callers must not retry, they should close the file and treat it as failed!
class WritableFile {
 public:
  WritableFile(const WritableFile&) = delete;
  WritableFile& operator=(const WritableFile&) = delete;
  virtual Status Append(std::string_view data) = 0;

  // Flush and sync data to physical storage. Good for power loss.
  virtual Status Sync() = 0;

  // Pushes buffered userspace data to OS page cache. Good for process crash.
  virtual Status Flush() = 0;

  // Flush remaining data and close file, reports for I/O errors.
  [[nodiscard]] virtual Status Close() = 0;
  // closes the file if close() is not being called. (to know about status close() must be called).
  virtual ~WritableFile() = default;

 protected:
  WritableFile() = default;
};

// Sequential read only file for WAL recovery and manifest.
// also here- not thread safe
class SequentialFile {
 public:
  SequentialFile(const SequentialFile&) = delete;
  SequentialFile& operator=(const SequentialFile&) = delete;

  // Reads up to n bytes into *result, overwriting its previous contents.
  // returns OK with fewer than n bytes (or empty) only on EOF.
  virtual Status Read(size_t n, std::string* result) = 0;

  virtual ~SequentialFile() = default;

 protected:
  SequentialFile() = default;
};

// Stateless random-access read only file for SSTable lookups and scans.
// Safe for concurrent use from multiple threads without external locking.
class RandomAccessFile {
 public:
  RandomAccessFile(const RandomAccessFile&) = delete;
  RandomAccessFile& operator=(const RandomAccessFile&) = delete;

  // Reads up to n bytes starting at offset into *result, overwriting previous content. returns OK
  // with fewer bytes, the caller decides whether that is corruption
  virtual Status Read(uint64_t offset, size_t n, std::string* result) const = 0;

  virtual ~RandomAccessFile() = default;

 protected:
  RandomAccessFile() = default;
};

class FileLock {
 public:
  FileLock(const FileLock&) = delete;
  FileLock& operator=(const FileLock&) = delete;
  virtual ~FileLock() = default;

 protected:
  FileLock() = default;
};

// Abstraction over OS filesystem operations and file locking.
// Thread safe implementations are a must!
class FileSystem {
 public:
  // default for DBImpl
  static FileSystem* Default();

  FileSystem(const FileSystem&) = delete;
  FileSystem& operator=(const FileSystem&) = delete;

  virtual Status NewWritableFile(const std::string& path,
                                 std::unique_ptr<WritableFile>* result) = 0;
  virtual Status NewSequentialFile(const std::string& path,
                                   std::unique_ptr<SequentialFile>* result) = 0;
  virtual Status NewRandomAccessFile(const std::string& path,
                                     std::unique_ptr<RandomAccessFile>* result) = 0;

  // Syncs directory metadata so file creations and renames survive power loss.
  virtual Status SyncDir(const std::string& dir) = 0;

  // Stores filenames inside dir (excluding "." and "..") into *result, overwriting its previous
  // contents on OK.
  virtual Status GetChildren(const std::string& dir, std::vector<std::string>* result) = 0;

  virtual Status CreateDir(const std::string& dir) = 0;

  // If 'to' exists it will be switched atomically.
  virtual Status RenameFile(const std::string& from, const std::string& to) = 0;

  // Acquires an exclusive, non-blocking process lock on path.
  virtual Status LockFile(const std::string& path, std::unique_ptr<FileLock>* lock) = 0;

  // returns OK if path exists, NotFound if not, IOError on failure
  virtual Status FileExists(const std::string& path) = 0;
  virtual Status DeleteFile(const std::string& path) = 0;

  virtual Status GetFileSize(const std::string& path, uint64_t* size) = 0;
  virtual ~FileSystem() = default;

 protected:
  FileSystem() = default;
};

}  // namespace titankv
