include(FetchContent)

# define dependency for GoogleTest from Github
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.16.0
  GIT_SHALLOW TRUE
)

# download and add library for project build tree
FetchContent_MakeAvailable(googletest)

# test executable creation
add_executable(titankv_tests
  unit/sanity_test.cc
  unit/status_test.cc
  unit/posix_file_system_test.cc
  unit/coding_test.cc
  unit/crc32c_test.cc
)

# use the PRIVATE src directory for tests
target_include_directories(titankv_tests
 PRIVATE ${PROJECT_SOURCE_DIR}/src)

# link to library and to GTest
target_link_libraries(titankv_tests
  PRIVATE
    titankv
    GTest::gtest_main
)

# load built module of GoogleTest and Ctest to integrate with CMake
include(GoogleTest)

# discover of all test cases in titankv_tests
gtest_discover_tests(titankv_tests)
