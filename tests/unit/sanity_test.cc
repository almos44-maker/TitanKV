#include <gtest/gtest.h>

// basic check of GoogleTest
TEST(SanityTest, GTestWorks) {
  EXPECT_TRUE(true);
  EXPECT_EQ(1 + 1, 2);
}
// for later- test integration with titankv library
