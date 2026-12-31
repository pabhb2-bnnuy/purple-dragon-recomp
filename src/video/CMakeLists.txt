add_library(ember_video STATIC thp.cpp)
target_include_directories(ember_video PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ember_video PRIVATE ember_warnings)
