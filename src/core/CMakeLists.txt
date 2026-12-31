add_library(ember_core STATIC frame_clock.cpp frame_limiter.cpp precise_sleep.cpp settings.cpp worker.cpp)
target_include_directories(ember_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ember_core PRIVATE ember_warnings)
