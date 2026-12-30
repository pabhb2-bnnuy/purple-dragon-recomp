# A project of its own, because it needs the player's disc. See docs/feasibility.md.
cmake_minimum_required(VERSION 3.25)
project(ember_recompile C CXX)

set(EMBER_ELF "" CACHE FILEPATH "spyro06.elf, taken from the player's disc")
if(NOT EXISTS "${EMBER_ELF}")
  message(FATAL_ERROR "Set EMBER_ELF to the spyro06.elf from your own disc")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(CMAKE_CXX_STANDARD 20)

set(files 64)
set(generated ${CMAKE_BINARY_DIR}/generated)
set(sources ${generated}/table.c)
math(EXPR last "${files} - 1")
foreach(i RANGE ${last})
  string(LENGTH "${i}" digits)
  math(EXPR zeros "3 - ${digits}")
  string(REPEAT "0" ${zeros} padding)
  list(APPEND sources ${generated}/game_${padding}${i}.c)
endforeach()
add_custom_command(
  OUTPUT ${sources} ${generated}/symbols.h ${generated}/table.h
  COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/recompile.py
          ${EMBER_ELF} ${generated} --files ${files}
  DEPENDS recompile.py ${EMBER_ELF}
  VERBATIM
)

add_executable(run_original run_original.cpp ../../src/formats/crc32.cpp ${sources})
target_include_directories(run_original PRIVATE ${generated} . ../../src)
if(MSVC)
  # Generated code has labels, variables and conversions that a person would not write.
  target_compile_options(run_original PRIVATE /W3 /wd4102 /wd4101 /wd4146 /wd4723 /utf-8)
  target_compile_definitions(run_original PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
