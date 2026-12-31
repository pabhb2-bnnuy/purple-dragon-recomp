add_library(ember_formats STATIC
  byte_source.cpp
  ciso.cpp
  crc32.cpp
  gamecube_disc.cpp
  ini_file.cpp
  material.cpp
  model.cpp
  rkv.cpp
  safe_path.cpp
  texture.cpp
)
target_include_directories(ember_formats PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ember_formats PRIVATE ember_warnings)
