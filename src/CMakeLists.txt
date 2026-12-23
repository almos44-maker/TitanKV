# library creation
add_library(titankv
  common/status.cc
  common/coding.cc
  common/crc32c.cc
  fs/posix_file_system.cc
)

# C++ as public
target_compile_features(titankv
  PUBLIC
    cxx_std_20
)

# cancel non-standard extensions
set_target_properties(titankv PROPERTIES
  CXX_EXTENSIONS OFF
)

# include as public for library uses, src as private (won't be  in  #include)
target_include_directories(titankv
  PUBLIC
    ${PROJECT_SOURCE_DIR}/include
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# compile warnings as PRIVATE
target_compile_options(titankv
  PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)
