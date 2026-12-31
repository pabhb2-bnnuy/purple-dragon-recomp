add_library(ember_sound STATIC mixer.cpp)
target_include_directories(ember_sound PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ember_sound PRIVATE ember_warnings)
