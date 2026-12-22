#include <gtest/gtest.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <latch>
#include <limits>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "fs/file_system.h"
#include "titankv/status.h"

namespace titankv {
namespace {

class PosixFileSystemTest : public ::testing::Test {
 protected:
  static constexpr std::size_t kBufferSize = 64 * 1024;
  static constexpr auto kMaxOff = static_cast<uint64_t>(std::numeric_limits<off_t>::max());

  void SetUp() override {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    std::string name = std::string("titankv_") + info->test_suite_name() + "_" + info->name() +
                       "_" + std::to_string(::getpid());
    dir_ = (std::filesystem::temp_directory_path() / name).string();
    std::filesystem::remove_all(dir_);  // leftover from a crashed run
    std::filesystem::create_directories(dir_);
  }

  void TearDown() override { std::filesystem::remove_all(dir_); }

  // Full path of a file inside this test's directory.
  std::string Path(const std::string& name) const { return dir_ + "/" + name; }

  // Independent reader: checks results without using the code under test.
  static std::string ReadWithStd(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    EXPECT_TRUE(in.is_open()) << "Failed to open: " << path;
    std::ostringstream content;
    content << in.rdbuf();
    return content.str();
  }

  // Independent writer: prepares input files for read tests.
  static void WriteWithStd(const std::string& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary);
    out << data;
    out.flush();
    EXPECT_TRUE(out.good()) << "Failed to write: " << path;
  }

  // Deterministic non-repeating bytes (includes binary values / '\0')
  // so off-by-one or buffer-shift bugs cannot hide behind identical chars.
  static std::string MakePattern(std::size_t n) {
    std::string data(n, '\0');
    for (std::size_t i = 0; i < n; ++i) {
      data[i] = static_cast<char>((i * 31 + 17) % 251);
    }
    return data;
  }

  FileSystem* fs_ = FileSystem::Default();
  std::string dir_;
};

// WritableFile tests
TEST_F(PosixFileSystemTest, AppendSmallThenCloseRoundTrip) {
  // Arrange
  const std::string path = Path("small.dat");
  const std::string expected = MakePattern(128);
  std::unique_ptr<WritableFile> file;

  // Act
  Status s = fs_->NewWritableFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Append(expected);
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  s = file->Close();
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  // Assert
  EXPECT_EQ(ReadWithStd(path), expected);
}

TEST_F(PosixFileSystemTest, AppendExactlyBufferSizeWithEmptyBuffer) {
  // Arrange
  const std::string path = Path("buffSize.dat");
  const std::string expected = MakePattern(kBufferSize);
  std::unique_ptr<WritableFile> file;

  // Act
  Status s = fs_->NewWritableFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Append(expected);
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  // Assert
  EXPECT_EQ(ReadWithStd(path), expected);
  s = file->Close();
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(ReadWithStd(path), expected);
}

TEST_F(PosixFileSystemTest, AppendExactlyBufferSizeWithPartialBuffer) {
  // Arrange
  const std::string path = Path("buffSize.dat");
  const std::string initial_append = MakePattern(128);
  const std::string second_append = MakePattern(kBufferSize);
  std::unique_ptr<WritableFile> file;

  // Act
  Status s = fs_->NewWritableFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Append(initial_append);
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  s = file->Append(second_append);
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  // Assert
  s = file->Close();
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(ReadWithStd(path), initial_append + second_append);
}

TEST_F(PosixFileSystemTest, AppendLargerThanBuffer) {
  // Arrange
  const std::string path = Path("largerThanBuff.dat");
  const std::string expected = MakePattern(kBufferSize + 256);
  std::unique_ptr<WritableFile> file;

  // Act
  Status s = fs_->NewWritableFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Append(expected);
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  s = file->Close();
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  // Assert
  EXPECT_EQ(ReadWithStd(path), expected);
}

TEST_F(PosixFileSystemTest, ManySmallAppendsFillBufferExactly) {
  // Arrange
  const std::string path = Path("manySmall.dat");
  const std::string small = MakePattern(kBufferSize / 64);
  std::string full = "";
  std::unique_ptr<WritableFile> file;

  // Act
  Status s = fs_->NewWritableFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);
  for (int i = 0; i < 64; i++) {
    s = file->Append(small);
    ASSERT_TRUE(s.IsOk()) << s.ToString();
    full += small;
  }
  s = file->Append("x");
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  // Assert
  EXPECT_EQ(ReadWithStd(path), full);
}

TEST_F(PosixFileSystemTest, FlushMakesDataVisibleToReader) {
  // Arrange
  const std::string path = Path("flushVisible.dat");
  const std::string expected = MakePattern(128);
  std::unique_ptr<WritableFile> file;

  // Act
  Status s = fs_->NewWritableFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Append(expected);
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  s = file->Flush();
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  s = file->Close();
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  // Assert
  EXPECT_EQ(ReadWithStd(path), expected);
}

TEST_F(PosixFileSystemTest, DestructorFlushesWithoutClose) {
  // Arrange
  const std::string path = Path("DestructorFlush.dat");
  const std::string expected = MakePattern(256);
  {
    std::unique_ptr<WritableFile> file;
    // Act
    Status s = fs_->NewWritableFile(path, &file);
    ASSERT_TRUE(s.IsOk()) << s.ToString();
    ASSERT_NE(file, nullptr);

    s = file->Append(expected);
    ASSERT_TRUE(s.IsOk()) << s.ToString();
  }

  // Assert
  EXPECT_EQ(ReadWithStd(path), expected);
}

TEST_F(PosixFileSystemTest, CloseTwiceIsOk) {
  // Arrange
  const std::string path = Path("closeTwice.dat");
  std::unique_ptr<WritableFile> file;

  // Act
  Status s = fs_->NewWritableFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Close();
  Status c = file->Close();

  // Assert
  EXPECT_TRUE(s.IsOk() && c.IsOk());
}

TEST_F(PosixFileSystemTest, SyncThenReadBack) {
  // Arrange
  const std::string path = Path("syncRead.dat");
  const std::string expected = MakePattern(128);
  std::unique_ptr<WritableFile> file;

  // Act
  Status s = fs_->NewWritableFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Append(expected);
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  s = file->Sync();
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  // Assert
  EXPECT_EQ(ReadWithStd(path), expected);
}

// SequentialFile tests
TEST_F(PosixFileSystemTest, ConsecutiveReadsContinue) {
  // Arrange
  const std::string path = Path("consecutiveReads.dat");
  const std::string expected = MakePattern(1024);
  std::string result;
  std::unique_ptr<SequentialFile> file;
  WriteWithStd(path, expected);

  // Act & Assert
  Status s = fs_->NewSequentialFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Read(500, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(0, 500));

  s = file->Read(64, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(500, 64));

  s = file->Read(124, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(564, 124));

  s = file->Read(100, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(688, 100));
}

TEST_F(PosixFileSystemTest, ShortReadAtEof) {
  // Arrange
  const std::string path = Path("shortReadEOF.dat");
  const std::string expected = MakePattern(100);
  std::string result;
  std::unique_ptr<SequentialFile> file;
  WriteWithStd(path, expected);

  // Act & Assert
  Status s = fs_->NewSequentialFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Read(70, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(0, 70));

  s = file->Read(50, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(70, 30));
}

TEST_F(PosixFileSystemTest, ReadAfterEofReturnsEmpty) {
  // Arrange
  const std::string path = Path("readAfterEofEmpty.dat");
  const std::string expected = MakePattern(100);
  std::string result;
  std::unique_ptr<SequentialFile> file;
  WriteWithStd(path, expected);

  // Act & Assert
  Status s = fs_->NewSequentialFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Read(100, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(0, 100));

  s = file->Read(50, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_TRUE(result.empty());
}

TEST_F(PosixFileSystemTest, ReadZeroBytesReturnsEmpty) {
  // Arrange
  const std::string path = Path("readAfterEofEmpty.dat");
  const std::string expected = MakePattern(100);
  std::string result;
  std::unique_ptr<SequentialFile> file;
  WriteWithStd(path, expected);

  // Act & Assert
  Status s = fs_->NewSequentialFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Read(0, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_TRUE(result.empty());

  // added to see if reading zero bytes wont change the marker
  s = file->Read(10, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(0, 10));
}

// RandomAccessFile tests
TEST_F(PosixFileSystemTest, ReadAtOffset) {
  // Arrange
  const std::string path = Path("readAtOffset.dat");
  const std::string expected = MakePattern(1024);
  std::string result;
  std::unique_ptr<RandomAccessFile> file;
  WriteWithStd(path, expected);

  // Act & Assert
  Status s = fs_->NewRandomAccessFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Read(500, 100, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(500, 100));

  s = file->Read(0, 64, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(0, 64));

  s = file->Read(900, 124, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(900, 124));

  s = file->Read(500, 100, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(500, 100));
}

TEST_F(PosixFileSystemTest, ReadPastEndIsShort) {
  // Arrange
  const std::string path = Path("readPastEnd.dat");
  const std::string expected = MakePattern(100);
  std::string result;
  std::unique_ptr<RandomAccessFile> file;
  WriteWithStd(path, expected);

  // Act & Assert
  Status s = fs_->NewRandomAccessFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Read(80, 30, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(result, expected.substr(80, 20));

  // test also reading beyond the size of 100, which is ok and empty string
  s = file->Read(150, 50, &result);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_TRUE(result.empty());
}

TEST_F(PosixFileSystemTest, OffsetOverflowIsInvalidArgument) {
  // Arrange
  const std::string path = Path("offsetOverflow.dat");
  const std::string expected = MakePattern(kBufferSize);
  std::string result;
  std::unique_ptr<RandomAccessFile> file;
  WriteWithStd(path, expected);

  // Act & Assert
  Status s = fs_->NewRandomAccessFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  s = file->Read(kMaxOff + 1, 30, &result);
  ASSERT_TRUE(s.IsInvalidArgument());
  ASSERT_TRUE(result.empty());
}

constexpr int kNumThreads = 8;
constexpr int kReadsPerThread = 400;

TEST_F(PosixFileSystemTest, ConcurrentReadsAreCorrect) {
  // Arrange
  const std::string path = Path("concurrentReads.dat");
  const std::string expected = MakePattern(kBufferSize);
  std::unique_ptr<RandomAccessFile> file;
  WriteWithStd(path, expected);

  Status s = fs_->NewRandomAccessFile(path, &file);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(file, nullptr);

  // threads init with latch to enforce concurrency
  std::latch start_gate(kNumThreads);
  std::vector<std::thread> threads;
  threads.reserve(kNumThreads);

  // Act & Assert

  for (int t = 0; t < kNumThreads; t++) {
    threads.emplace_back([&start_gate, &file, &expected, t]() {
      std::mt19937 rng(42 + t);
      std::uniform_int_distribution<std::size_t> offset_dist(0, expected.size() - 1);
      std::uniform_int_distribution<std::size_t> len_dist(1, 4096);
      start_gate.arrive_and_wait();
      std::string out;
      for (int i = 0; i < kReadsPerThread; i++) {
        std::size_t offset = offset_dist(rng);
        std::size_t len = len_dist(rng);
        Status local_s = file->Read(offset, len, &out);
        ASSERT_TRUE(local_s.IsOk()) << local_s.ToString();
        ASSERT_EQ(out, expected.substr(offset, len));
      }
    });
  }
  for (auto& th : threads) {
    th.join();
  }
}

// File System tests
TEST_F(PosixFileSystemTest, EmptyPathIsInvalidArgument) {
  // Arrange
  std::unique_ptr<FileLock> lock;
  std::vector<std::string> children;
  uint64_t size = 0;

  // Assert
  EXPECT_TRUE(fs_->DeleteFile("").IsInvalidArgument());
  EXPECT_TRUE(fs_->CreateDir("").IsInvalidArgument());
  EXPECT_TRUE(fs_->GetFileSize("", &size).IsInvalidArgument());
  EXPECT_TRUE(fs_->GetChildren("", &children).IsInvalidArgument());
  EXPECT_TRUE(fs_->LockFile("", &lock).IsInvalidArgument());
  EXPECT_TRUE(fs_->SyncDir("").IsInvalidArgument());

  // empty to/from in RenameFile
  const std::string valid = Path("valid.dat");
  EXPECT_TRUE(fs_->RenameFile("", valid).IsInvalidArgument());
  EXPECT_TRUE(fs_->RenameFile(valid, "").IsInvalidArgument());
}

TEST_F(PosixFileSystemTest, MissingPathsReturnNotFound) {
  // Arrange
  std::unique_ptr<FileLock> lock;
  std::vector<std::string> children;
  std::string wrong = Path("none");
  uint64_t size = 0;

  // Assert
  EXPECT_TRUE(fs_->DeleteFile(wrong).IsNotFound());
  EXPECT_TRUE(fs_->CreateDir(Path("no_parent/child")).IsNotFound());
  EXPECT_TRUE(fs_->GetFileSize(wrong, &size).IsNotFound());
  EXPECT_TRUE(fs_->GetChildren(wrong, &children).IsNotFound());
  EXPECT_TRUE(fs_->LockFile(Path("missing_dir/LOCK"), &lock).IsNotFound());
  EXPECT_TRUE(fs_->SyncDir(wrong).IsNotFound());

  // wromg to/from path in RenameFile
  const std::string valid = Path("valid.dat");
  WriteWithStd(valid, "abc");
  EXPECT_TRUE(fs_->RenameFile(Path("missing_dir/dst.dat"), valid).IsNotFound());
  EXPECT_TRUE(fs_->RenameFile(valid, Path("missing_dir/dst.dat")).IsNotFound());
}

TEST_F(PosixFileSystemTest, RenameReplacesExistingFile) {
  // Arrange
  std::string src = Path("src.dat");
  std::string src_data = MakePattern(128);
  WriteWithStd(src, src_data);
  std::string dst = Path("dst.dat");
  std::string dst_data(256, 'X');
  WriteWithStd(dst, dst_data);

  // Act
  Status s = fs_->RenameFile(src, dst);
  ASSERT_TRUE(s.IsOk());

  // Assert
  EXPECT_EQ(ReadWithStd(dst), src_data);
  EXPECT_FALSE(fs_->FileExists(src).IsOk());
  uint64_t size;
  s = fs_->GetFileSize(dst, &size);
  EXPECT_TRUE(s.IsOk()) << s.ToString();
  EXPECT_EQ(size, src_data.size());
}

TEST_F(PosixFileSystemTest, GetChildrenListsFilesWithoutDots) {
  // Arrange- dir and its sub-directories
  const std::string sub_dir = Path("children_test");
  ASSERT_TRUE(fs_->CreateDir(sub_dir).IsOk());

  WriteWithStd(sub_dir + "/a.sst", "data_a");
  WriteWithStd(sub_dir + "/b.wal", "data_b");
  WriteWithStd(sub_dir + "/MANIFEST-001", "data_m");

  // Act
  std::vector<std::string> children;
  Status s = fs_->GetChildren(sub_dir, &children);
  ASSERT_TRUE(s.IsOk()) << s.ToString();

  // Assert- sorting because it is not promised by OS
  std::sort(children.begin(), children.end());
  const std::vector<std::string> expected = {"MANIFEST-001", "a.sst", "b.wal"};
  EXPECT_EQ(children, expected);
}

TEST_F(PosixFileSystemTest, GetChildrenLeavesResultUntouchedOnFailure) {
  // Arrange
  std::vector<std::string> children = {"keep me"};

  // Act
  Status s = fs_->GetChildren(Path("no_existance"), &children);

  // Assert
  ASSERT_TRUE(s.IsNotFound());
  ASSERT_EQ(children, std::vector<std::string>{"keep me"});
}

TEST_F(PosixFileSystemTest, CreateDirAndSyncDir) {
  const std::string new_dir = Path("new_dir");
  ASSERT_TRUE(fs_->CreateDir(new_dir).IsOk());
  EXPECT_TRUE(fs_->FileExists(new_dir).IsOk());
  EXPECT_TRUE(fs_->SyncDir(new_dir).IsOk());
}

TEST_F(PosixFileSystemTest, DeleteFileRemovesIt) {
  std::string path = Path("to_remove");
  WriteWithStd(path, "remove me!");
  Status s = fs_->FileExists(path);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  s = fs_->DeleteFile(path);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  s = fs_->FileExists(path);
  ASSERT_TRUE(s.IsNotFound()) << s.ToString();
}

TEST_F(PosixFileSystemTest, GetFileSizeMatchesWritten) {
  // Arrange
  std::string size_to_match = MakePattern(1024);
  std::string path = Path("size.match");
  WriteWithStd(path, size_to_match);
  uint64_t file_size;
  // Act
  Status s = fs_->GetFileSize(path, &file_size);
  // Assert
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_EQ(size_to_match.size(), static_cast<size_t>(file_size));
}

TEST_F(PosixFileSystemTest, SecondLockFailsWhileFirstHeld) {
  std::string LOCK = Path("locked.file");
  std::unique_ptr<FileLock> lock_ptr;
  Status s = fs_->LockFile(LOCK, &lock_ptr);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  std::unique_ptr<FileLock> second_lock_ptr;
  s = fs_->LockFile(LOCK, &second_lock_ptr);
  ASSERT_FALSE(s.IsOk()) << s.ToString();
  EXPECT_EQ(second_lock_ptr, nullptr);
}

TEST_F(PosixFileSystemTest, LockSucceedsAfterRelease) {
  std::string LOCK = Path("lockedThenFree.file");
  Status s;
  {
    std::unique_ptr<FileLock> lock_ptr;
    s = fs_->LockFile(LOCK, &lock_ptr);
    ASSERT_TRUE(s.IsOk()) << s.ToString();
    ASSERT_NE(lock_ptr, nullptr);
  }
  std::unique_ptr<FileLock> second_lock;
  s = fs_->LockFile(LOCK, &second_lock);
  ASSERT_TRUE(s.IsOk()) << s.ToString();
  ASSERT_NE(second_lock, nullptr);
}

}  // namespace
}  // namespace titankv
