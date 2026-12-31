add_library(purple_core STATIC frame_clock.cpp frame_limiter.cpp precise_sleep.cpp settings.cpp worker.cpp)
target_include_directories(purple_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(purple_core PRIVATE purple_warnings)
