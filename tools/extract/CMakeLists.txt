add_executable(purple-extract main.cpp)
target_link_libraries(purple-extract PRIVATE purple_formats purple_warnings)
if(WIN32)
  # UTF-8 arguments and output, so accents in paths work.
  target_sources(purple-extract PRIVATE ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
endif()
