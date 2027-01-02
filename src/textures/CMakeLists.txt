add_library(purple_textures STATIC bc7.cpp button_icons.cpp canvas.cpp enlarge.cpp save_icon.cpp sheets.cpp texture_pack.cpp)
target_include_directories(purple_textures PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(purple_textures PUBLIC purple_formats PRIVATE purple_warnings)
