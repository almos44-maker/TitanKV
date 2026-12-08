#include "titankv/status.h"

#include <gtest/gtest.h>

namespace titankv {

// test of default constructor
TEST(StatusTest, DefaultIsOk) {
  Status s;
  EXPECT_TRUE(s.IsOk());
  EXPECT_EQ(s.code(), Status::Code::kOk);
  EXPECT_TRUE(s.message().empty());
  EXPECT_EQ(s.ToString(), "OK");
  EXPECT_FALSE(s.IsNotFound());
}

// test of Ok factory
TEST(StatusTest, StaticOkFactory) {
  Status s = Status::Ok();
  EXPECT_TRUE(s.IsOk());
  EXPECT_EQ(s.ToString(), "OK");
}

// testing of error Status with message
TEST(StatusTest, ErrorWithMessage) {
  Status s = Status::NotFound("key 24 is missing");
  EXPECT_TRUE(s.IsNotFound());
  EXPECT_EQ(s.code(), Status::Code::kNotFound);
  EXPECT_FALSE(s.IsOk());
  EXPECT_FALSE(s.IsCorruption());
  EXPECT_EQ(s.message(), "key 24 is missing");
  EXPECT_EQ(s.ToString(), "Not Found: key 24 is missing");
}

// testing of error Status with no message
TEST(StatusTest, ErrorNoMessage) {
  Status s = Status::IOError();
  EXPECT_FALSE(s.IsOk());
  EXPECT_TRUE(s.message().empty());
  EXPECT_TRUE(s.IsIOError());
  EXPECT_EQ(s.code(), Status::Code::kIOError);
  EXPECT_EQ(s.ToString(), "IO Error");
}

// testing of copy and move on Status
TEST(StatusTest, CopyAndMove) {
  Status original = Status::Corruption("checksum mismatch");

  Status copied = original;
  EXPECT_TRUE(copied.IsCorruption());
  EXPECT_FALSE(copied.IsOk());
  EXPECT_EQ(copied.ToString(), "Corruption: checksum mismatch");

  Status moved = std::move(original);
  EXPECT_TRUE(moved.IsCorruption());
  EXPECT_FALSE(moved.IsOk());
  EXPECT_EQ(moved.message(), "checksum mismatch");
}
}  // namespace titankv
