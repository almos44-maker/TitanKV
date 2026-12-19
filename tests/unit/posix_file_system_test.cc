#include <gtest/gtest.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>

#include "fs/file_system.h"
#include "titankv/status.h"

namespace titankv {
namespace {

class PosixFileSystemTest : public ::testing::Test {
 protected:
  static constexpr std::size_t kBufferSize = 64 * 1024;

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

}  // namespace
}  // namespace titankv
