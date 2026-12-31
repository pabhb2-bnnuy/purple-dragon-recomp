add_library(purple_video STATIC thp.cpp)
target_include_directories(purple_video PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(purple_video PRIVATE purple_warnings)
