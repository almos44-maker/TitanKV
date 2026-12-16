#include "fs/posix_file_system.h"

#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>

#include "fs/file_system.h"
#include "titankv/status.h"

constexpr std::size_t kBufferSize = 64 * 1024;
constexpr auto kMaxOff = static_cast<uint64_t>(std::numeric_limits<off_t>::max());

namespace titankv {

namespace {
Status captureError(const std::string& path, int err_num) {
  if (err_num == ENOTDIR || err_num == ENOENT) {
    return Status::NotFound(path + "|||" + std::generic_category().message(err_num));
  } else {
    return Status::IOError(path + "|||" + std::generic_category().message(err_num));
  }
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
        return captureError(path_, err_num);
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
      return captureError(path_, err_num);
    }
    return Status::Ok();
  }

  [[nodiscard]] Status Close() override {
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
        s = captureError(path_, err_num);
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
  PosixSequentialFile(int fd, std::string path) : fd_(fd), path_(path) {}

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
        return captureError(path_, err_num);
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
  PosixRandomAccessFile(int fd, std::string path) : fd_(fd), path_(path) {}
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
        return captureError(path_, err_num);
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
  PosixFileLock(int fd, std::string path) : fd_(fd), path_(path) {}
  ~PosixFileLock() override {
    if (fd_ >= 0) {
      ::close(fd_);
      fd_ = -1;
    }
  }
};
}  // namespace

}  // namespace titankv
