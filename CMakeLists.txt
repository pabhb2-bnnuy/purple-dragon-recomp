cmake_minimum_required(VERSION 3.25)
project(emberwing VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Warnings for our own code only: third-party targets do not link this.
add_library(ember_warnings INTERFACE)
if(MSVC)
  target_compile_options(ember_warnings INTERFACE /W4 /WX /permissive- /utf-8)
else()
  target_compile_options(ember_warnings INTERFACE -Wall -Wextra -Wpedantic -Werror)
endif()

add_subdirectory(src/formats)
add_subdirectory(tools/extract)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
