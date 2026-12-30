add_executable(ember-viewer main.cpp game_files.cpp)
target_link_libraries(ember-viewer PRIVATE ember_core ember_formats ember_renderer ember_warnings)
target_sources(ember-viewer PRIVATE ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
