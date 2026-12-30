add_executable(ember-extract main.cpp)
target_link_libraries(ember-extract PRIVATE ember_formats ember_warnings)
if(WIN32)
  # UTF-8 arguments and output, so accents in paths work.
  target_sources(ember-extract PRIVATE utf8.manifest)
endif()
