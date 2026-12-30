add_executable(ember-run main.cpp)
target_link_libraries(ember-run PRIVATE ember_runtime ember_warnings)
target_sources(ember-run PRIVATE ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
