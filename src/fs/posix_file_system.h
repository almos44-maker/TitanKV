#pragma once
#include "fs/file_system.h"

namespace titankv {
class PosixFileSystem : public FileSystem {
 public:
  PosixFileSystem() = default;
  Status NewWritableFile(const std::string& path, std::unique_ptr<WritableFile>* result) override;
  Status NewSequentialFile(const std::string& path,
                           std::unique_ptr<SequentialFile>* result) override;
  Status NewRandomAccessFile(const std::string& path,
                             std::unique_ptr<RandomAccessFile>* result) override;

  // Syncs directory metadata so file creations and renames survive power loss.
  Status SyncDir(const std::string& dir) override;

  // Stores filenames inside dir (excluding "." and "..") into *result, overwriting its previous
  // contents on OK.
  Status GetChildren(const std::string& dir, std::vector<std::string>* result) override;

  Status CreateDir(const std::string& dir) override;

  // If 'to' exists it will be switched atomically.
  Status RenameFile(const std::string& from, const std::string& to) override;

  // Acquires an exclusive, non-blocking process lock on path.
  Status LockFile(const std::string& path, std::unique_ptr<FileLock>* lock) override;

  // returns OK if path exists, NotFound if not, IOError on failure
  Status FileExists(const std::string& path) override;
  Status DeleteFile(const std::string& path) override;

  Status GetFileSize(const std::string& path, uint64_t* size) override;
  ~PosixFileSystem() = default;
};

}  // namespace titankv
