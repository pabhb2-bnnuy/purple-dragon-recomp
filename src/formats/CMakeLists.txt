add_library(purple_formats STATIC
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
target_include_directories(purple_formats PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(purple_formats PRIVATE purple_warnings)
