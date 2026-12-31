add_executable(purple-run main.cpp)
target_link_libraries(purple-run PRIVATE purple_runtime purple_warnings)
target_sources(purple-run PRIVATE ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
