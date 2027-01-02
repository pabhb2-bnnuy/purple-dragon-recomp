cmake_minimum_required(VERSION 3.25)
project(purple-dragon-recomp VERSION 0.1.0 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# CMake asks MSVC not to inline small functions in builds with debug information. We want both.
foreach(language C CXX)
  string(REPLACE "/Ob1" "/Ob3" CMAKE_${language}_FLAGS_RELWITHDEBINFO
    "${CMAKE_${language}_FLAGS_RELWITHDEBINFO}")
endforeach()
# It also asks to link in steps, which is quicker but adds a jump to each call.
if(MSVC)
  add_link_options($<$<CONFIG:RelWithDebInfo>:/INCREMENTAL:NO>
                   $<$<CONFIG:RelWithDebInfo>:/OPT:REF> $<$<CONFIG:RelWithDebInfo>:/OPT:ICF>)
endif()

option(PURPLE_BUILD_APP "Build the game itself (downloads SDL3)" ON)

set(PURPLE_DISC "" CACHE FILEPATH "Your disc image. With it, the game itself is built")

# Warnings for our own code only: third-party targets do not link this.
add_library(purple_warnings INTERFACE)
if(MSVC)
  target_compile_options(purple_warnings INTERFACE /W4 /WX /permissive- /utf-8)
else()
  target_compile_options(purple_warnings INTERFACE -Wall -Wextra -Wpedantic -Werror)
endif()

add_subdirectory(src/core)
add_subdirectory(src/formats)
add_subdirectory(src/textures)
add_subdirectory(tools/extract)
if(PURPLE_BUILD_APP)
  include(cmake/SDL3.cmake)
  include(cmake/FidelityFX.cmake)
  add_subdirectory(src/renderer)
  add_subdirectory(tools/viewer)
endif()
add_subdirectory(src/graphics)
add_subdirectory(src/presence)
add_subdirectory(src/saves)
add_subdirectory(src/sound)
add_subdirectory(src/video)
add_subdirectory(src/model)
if(PURPLE_DISC)
  if(NOT EXISTS "${PURPLE_DISC}")
    message(FATAL_ERROR "PURPLE_DISC: there is no file ${PURPLE_DISC}")
  endif()
  add_subdirectory(src/runtime)
  add_subdirectory(src/game)
  add_subdirectory(tools/run)
  if(PURPLE_BUILD_APP)
    include(cmake/Models.cmake)
    add_subdirectory(src/hd)
    add_subdirectory(src/app)
  endif()
endif()

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
