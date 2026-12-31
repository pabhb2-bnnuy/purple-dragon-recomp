# The game itself, translated from the player's disc, and what it needs to run on a PC.
# Everything generated here comes from the disc: it stays in the build folder.
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(disc ${PURPLE_DISC})
set(program ${CMAKE_CURRENT_BINARY_DIR}/disc/spyro06.elf)
add_custom_command(
  OUTPUT ${program}
  COMMAND purple-extract extract ${disc} ${CMAKE_CURRENT_BINARY_DIR}/disc spyro06.elf
  DEPENDS ${disc}
  COMMENT "Taking the program from your disc"
  VERBATIM
)

set(count 64)
set(generated ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(sources ${generated}/table.c)
math(EXPR last "${count} - 1")
foreach(i RANGE ${last})
  string(LENGTH "${i}" digits)
  math(EXPR zeros "3 - ${digits}")
  string(REPEAT "0" ${zeros} padding)
  list(APPEND sources ${generated}/game_${padding}${i}.c)
endforeach()
set(tools ${PROJECT_SOURCE_DIR}/tools/recompile)
set(translator ${tools}/recompile.py)
set(frame_steps ${tools}/frame_steps.txt)
add_custom_command(
  OUTPUT ${sources}
  COMMAND Python3::Interpreter ${translator} ${program} ${generated} --files ${count}
          --frame-steps ${frame_steps}
  DEPENDS ${translator} ${tools}/addresses.py ${tools}/decimals.py ${tools}/instructions.py
          ${tools}/program.py ${tools}/registers.py ${frame_steps} ${program}
  COMMENT "Translating the game"
  VERBATIM
)
add_library(purple_translated STATIC ${sources})
target_include_directories(purple_translated PRIVATE ${PROJECT_SOURCE_DIR}/src)
if(MSVC)
  # Generated code has labels, variables and conversions that a person would not write.
  # AVX2 (PCs since 2013) multiplies and adds in one step, as the console did all the time.
  target_compile_options(purple_translated PRIVATE /W3 /wd4101 /wd4102 /wd4146 /wd4244 /wd4723
                         /utf-8 /GS- /arch:AVX2)
else()
  target_compile_options(purple_translated PRIVATE -mavx2 -mfma)
endif()

add_library(purple_runtime STATIC cards.cpp console.cpp devices.cpp machine.cpp os.cpp
  replacements.cpp threads.cpp)
target_link_libraries(purple_runtime
  PUBLIC purple_formats purple_saves purple_sound purple_translated
  PRIVATE purple_core purple_video purple_warnings
)
if(MSVC)
  # Our C functions can throw: that is how the game stops.
  target_compile_options(purple_runtime PRIVATE /EHc-)
endif()
