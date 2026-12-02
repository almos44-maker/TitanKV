cmake_minimum_required(VERSION 3.21)

project(TitanKV
  VERSION 0.1.0
  LANGUAGES CXX)

option(TITANKV_BUILD_TESTS "Build tests for TitanKV" ${PROJECT_IS_TOP_LEVEL})

add_subdirectory(src)

if(TITANKV_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
