# Nothing here needs SDL nor what is translated from the disc, so it is ready in some seconds.
add_executable(purple-hd-maker main.cpp texture_maker.cpp video_maker.cpp)
target_link_libraries(purple-hd-maker PRIVATE purple_model purple_textures purple_video purple_warnings)
target_sources(purple-hd-maker PRIVATE ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
purple_copy_models(purple-hd-maker)
