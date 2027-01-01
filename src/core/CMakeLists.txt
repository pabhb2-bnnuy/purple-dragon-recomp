add_library(purple_core STATIC frame_clock.cpp frame_limiter.cpp pad_kind.cpp precise_sleep.cpp record_file.cpp settings.cpp slow_notes.cpp
  worker.cpp)
target_include_directories(purple_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(purple_core PRIVATE purple_warnings)
