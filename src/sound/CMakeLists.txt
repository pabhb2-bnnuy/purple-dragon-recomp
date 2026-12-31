add_library(purple_sound STATIC mixer.cpp)
target_include_directories(purple_sound PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(purple_sound PRIVATE purple_warnings)
