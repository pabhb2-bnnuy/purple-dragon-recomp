add_executable(purple-viewer main.cpp game_files.cpp)
target_link_libraries(purple-viewer PRIVATE purple_core purple_formats purple_renderer purple_warnings)
target_sources(purple-viewer PRIVATE ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
