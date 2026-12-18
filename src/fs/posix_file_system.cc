#include "fs/posix_file_system.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "fs/file_system.h"
#include "titankv/status.h"

namespace titankv {

namespace {

constexpr std::size_t kBufferSize = 64 * 1024;
constexpr auto kMaxOff = static_cast<uint64_t>(std::numeric_limits<off_t>::max());

Status CaptureError(const std::string& path, int err_num) {
  if (err_num == ENOTDIR || err_num == ENOENT) {
    return Status::NotFound(path + " : " + std::generic_category().message(err_num));
  } else {
    return Status::IOError(path + " : " + std::generic_category().message(err_num));
  }
}
// posix file opener helper
template <typename InterfaceType, typename ImplType>
Status OpenPosixFile(const std::string& path, std::unique_ptr<InterfaceType>* result, int flags,
                     mode_t mode = 0) {
  if (path.empty()) {
    return Status::InvalidArgument();
  }
  // open file with flags and mode- O_CLOEXEC prevents fd leakage when fork+exec is called by user
  int fd = ::open(path.c_str(), flags | O_CLOEXEC, mode);
  if (fd == -1) {
    return CaptureError(path, errno);
  }
  *result = std::make_unique<ImplType>(fd, path);
  return Status::Ok();
}

// returns parent directory of path
std::string GetParentDir(const std::string& path) {
  std::filesystem::path p(path);
  // ends with '/'
  if (!p.has_filename()) {
    p = p.parent_path();
  }
  std::string parent = p.parent_path().string();
  return parent.empty() ? "." : parent;
}

class PosixWritableFile : public WritableFile {
  int fd_;
  std::size_t pos_;
  std::string path_;
  std::array<char, kBufferSize> buffer_;

  Status WriteUnbuffered(std::string_view data) {
    const char* ptr = data.data();
    int err_num;
    std::size_t remaining = data.size();
    while (remaining > 0) {
      ssize_t n = ::write(fd_, ptr, remaining);
      if (n < 0) {
        err_num = errno;
        // signal interrupted to system call, so we run the loop once again
        if (err_num == EINTR) {
          continue;
        }
        // if only n==-1 we return IO Error
        return CaptureError(path_, err_num);
      }
      // safely casting to avoid compilation error, we know here that n>0, so it is safe to cast
      auto written = static_cast<std::size_t>(n);
      ptr += written;
      remaining -= written;
    }
    return Status::Ok();
  }

 public:
  PosixWritableFile(int fd, std::string path) : fd_(fd), pos_(0), path_(std::move(path)) {}

  Status Flush() override {
    // nothing to Flush
    if (pos_ == 0) {
      return Status::Ok();
    }
    // write to OS page cahce
    Status s = WriteUnbuffered(std::string_view(buffer_.data(), pos_));

    if (s.IsOk()) {
      pos_ = 0;
    }
    return s;
  }

  Status Append(std::string_view data) override {
    if (data.size() >= kBufferSize && pos_ == 0) {
      Status s = WriteUnbuffered(data);
      return s;
    }
    while (!data.empty()) {
      // if full, flush to kernel.
      if (pos_ == kBufferSize) {
        Status s = Flush();
        if (!s.IsOk()) return s;
      }
      // available space in buffer
      std::size_t space_left = kBufferSize - pos_;
      std::size_t chunk_size = std::min(data.size(), space_left);
      // copy to current space
      std::memcpy(buffer_.data() + pos_, data.data(), chunk_size);
      pos_ += chunk_size;
      data.remove_prefix(chunk_size);
      if (data.size() >= kBufferSize) {
        Status s = Flush();
        if (!s.IsOk()) return s;
        return WriteUnbuffered(data);
      }
    }
    return Status::Ok();
  }

  Status Sync() override {
    // empty the buufer.
    Status s = Flush();
    int err_num;
    if (!s.IsOk()) {
      return s;
    }
    // force OS to sync page cache to physical disk
    // EINTR loop same as in writeUnbuffered
    while (::fsync(fd_) < 0) {
      err_num = errno;
      if (err_num == EINTR) {
        continue;
      }
      return CaptureError(path_, err_num);
    }
    return Status::Ok();
  }

  Status Close() override {
    // Idempotency- prevention of re-closing
    if (fd_ < 0) {
      return Status::Ok();
    }
    int err_num;
    // trying to empty the buffer, saving the outcome (not stopping if failed)
    Status s = Flush();

    // closing file
    if (::close(fd_) < 0) {
      err_num = errno;
      // update failure in Status if Flush() scceeded
      if (s.IsOk()) {
        s = CaptureError(path_, err_num);
      }
    }
    fd_ = -1;
    return s;
  }

  ~PosixWritableFile() override {
    // making sure the file is closed
    if (fd_ >= 0) {
      static_cast<void>(Close());
    }
  }
};

class PosixSequentialFile : public SequentialFile {
  int fd_;
  std::string path_;

 public:
  PosixSequentialFile(int fd, std::string path) : fd_(fd), path_(std::move(path)) {}

  // Reads up to n bytes into *result, overwriting its previous contents.
  // returns OK with fewer than n bytes (or empty) only on EOF.
  Status Read(size_t n, std::string* result) override {
    result->resize(n);
    int err_num;
    std::size_t total_read = 0;
    while (total_read < n) {
      ssize_t res = ::read(fd_, result->data() + total_read, n - total_read);
      // EOF
      if (res == 0) {
        break;
      }
      // read #res chars
      if (res > 0) {
        total_read += static_cast<std::size_t>(res);
      }
      // failed
      if (res < 0) {
        err_num = errno;
        if (err_num == EINTR) {
          continue;
        }
        // IO Error if errno is not EINTR
        err_num = errno;
        result->clear();
        return CaptureError(path_, err_num);
      }
    }
    result->resize(total_read);
    return Status::Ok();
  }

  ~PosixSequentialFile() override {
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }
  }
};

class PosixRandomAccessFile : public RandomAccessFile {
  int fd_;
  std::string path_;

 public:
  PosixRandomAccessFile(int fd, std::string path) : fd_(fd), path_(std::move(path)) {}
  // Reads up to n bytes starting at offset into *result, overwriting previous content. returns OK
  // with fewer bytes, the caller decides whether that is corruption
  Status Read(uint64_t offset, size_t n, std::string* result) const override {
    if (offset > kMaxOff || n > kMaxOff - offset) {
      return Status::InvalidArgument("offset/size out of range for off_t");
    }
    int err_num;
    result->resize(n);
    std::size_t total_read = 0;
    while (total_read < n) {
      ssize_t res = ::pread(fd_, result->data() + total_read, n - total_read, offset + total_read);
      if (res == 0) {
        break;
      }
      if (res > 0) {
        total_read += static_cast<std::size_t>(res);
      }
      if (res < 0) {
        err_num = errno;
        if (err_num == EINTR) {
          continue;
        }
        err_num = errno;
        result->clear();
        return CaptureError(path_, err_num);
      }
    }
    result->resize(total_read);
    return Status::Ok();
  }

  ~PosixRandomAccessFile() override {
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }
  }
};

class PosixFileLock : public FileLock {
  int fd_;
  std::string path_;

 public:
  PosixFileLock(int fd, std::string path) : fd_(fd), path_(std::move(path)) {}
  ~PosixFileLock() override {
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }
  }
};
}  // namespace

// Default implementation
FileSystem* FileSystem::Default() {
  static PosixFileSystem fs;
  return &fs;
}
Status PosixFileSystem::NewWritableFile(const std::string& path,
                                        std::unique_ptr<WritableFile>* result) {
  return OpenPosixFile<WritableFile, PosixWritableFile>(path, result, O_WRONLY | O_CREAT | O_TRUNC,
                                                        0644);
}

Status PosixFileSystem::NewSequentialFile(const std::string& path,
                                          std::unique_ptr<SequentialFile>* result) {
  return OpenPosixFile<SequentialFile, PosixSequentialFile>(path, result, O_RDONLY);
}

Status PosixFileSystem::NewRandomAccessFile(const std::string& path,
                                            std::unique_ptr<RandomAccessFile>* result) {
  return OpenPosixFile<RandomAccessFile, PosixRandomAccessFile>(path, result, O_RDONLY);
}

// Syncs directory metadata so file creations and renames survive power loss.
Status PosixFileSystem::SyncDir(const std::string& dir) {
  if (dir.empty()) {
    return Status::InvalidArgument();
  }

  int fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd == -1) {
    return CaptureError(dir, errno);
  }
  Status s = Status::Ok();
  int res = 0;

  // sync directory metadata to disk
  do {
    res = ::fsync(fd);
  } while (res == -1 && errno == EINTR);

  if (res == -1) {
    s = CaptureError(dir, errno);
  }

  // close even if fsync fails
  if (::close(fd) == -1) {
    // save the error if there was no recent error
    if (s.IsOk() && errno != EINTR) {
      s = CaptureError(dir, errno);
    }
  }
  return s;
}

// Stores filenames inside dir (excluding "." and "..") into *result, overwriting its previous
// contents on OK.
Status PosixFileSystem::GetChildren(const std::string& dir, std::vector<std::string>* result) {
  if (dir.empty() || result == nullptr) {
    return Status::InvalidArgument();
  }
  DIR* d = ::opendir(dir.c_str());
  // returns nullptr on failure
  if (d == nullptr) {
    return CaptureError(dir, errno);
  }
  // local vector to swap to on success
  std::vector<std::string> local;
  int saved_errno = 0;
  // read directory loop, ends on nullptr (end of dir or an error)
  while (true) {
    errno = 0;
    auto* entry = ::readdir(d);
    if (entry == nullptr) {
      saved_errno = errno;
      break;
    }
    std::string_view file_name(entry->d_name);
    if (file_name == "." || file_name == "..") {
      continue;
    }
    local.emplace_back(file_name);
  }

  int close_res = ::closedir(d);
  int close_errno = errno;
  // saved errno for after closing (return after closing)
  if (saved_errno != 0) {
    return CaptureError(dir, saved_errno);
  }
  // proper close check
  if (close_res == -1 && close_errno != EINTR) {
    return CaptureError(dir, close_errno);
  }
  result->swap(local);
  return Status::Ok();
}

Status PosixFileSystem::CreateDir(const std::string& dir) {
  if (dir.empty()) {
    return Status::InvalidArgument();
  }
  int mkdir_result = ::mkdir(dir.c_str(), 0755);
  // EEXIST gets IOError
  if (mkdir_result == -1) {
    return CaptureError(dir, errno);
  }
  return SyncDir(GetParentDir(dir));
}

// If 'to' exists it will be switched atomically.
Status PosixFileSystem::RenameFile(const std::string& from, const std::string& to) {
  if (from.empty() || to.empty()) {
    return Status::InvalidArgument();
  }
  // atomic rename
  int rename_result = ::rename(from.c_str(), to.c_str());
  if (rename_result == -1) {
    return CaptureError(from, errno);
  }
  std::string from_parent = GetParentDir(from);
  std::string to_parent = GetParentDir(to);

  // same parent folder
  if (from_parent == to_parent) {
    return SyncDir(to_parent);
  }
  // two different parent folder
  Status s = SyncDir(from_parent);
  if (!s.IsOk()) {
    return s;
  }
  return SyncDir(to_parent);
}

// Acquires an exclusive, non-blocking process lock on path.
Status PosixFileSystem::LockFile(const std::string& path, std::unique_ptr<FileLock>* lock) {
  if (path.empty() || lock == nullptr) {
    return Status::InvalidArgument();
  }
  int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
  if (fd == -1) {
    return CaptureError(path, errno);
  }
  int errno_result;
  if (::flock(fd, LOCK_EX | LOCK_NB) == -1) {
    errno_result = errno;
    ::close(fd);
    return CaptureError(path, errno_result);
  }
  *lock = std::make_unique<PosixFileLock>(fd, path);
  return Status::Ok();
}

// returns OK if path exists, NotFound if not, IOError on failure
Status PosixFileSystem::FileExists(const std::string& path) {
  if (path.empty()) {
    return Status::InvalidArgument();
  }

  if (::access(path.c_str(), F_OK) == -1) {
    return CaptureError(path, errno);
  }
  return Status::Ok();
}

Status PosixFileSystem::DeleteFile(const std::string& path) {
  if (path.empty()) {
    return Status::InvalidArgument();
  }

  if (::unlink(path.c_str()) == -1) {
    return CaptureError(path, errno);
  }
  return SyncDir(GetParentDir(path));
}

Status PosixFileSystem::GetFileSize(const std::string& path, uint64_t* size) {
  if (path.empty() || size == nullptr) {
    return Status::InvalidArgument();
  }
  struct stat st {};
  if (::stat(path.c_str(), &st) == -1) {
    return CaptureError(path, errno);
  }
  *size = static_cast<uint64_t>(st.st_size);
  return Status::Ok();
}

}  // namespace titankv
