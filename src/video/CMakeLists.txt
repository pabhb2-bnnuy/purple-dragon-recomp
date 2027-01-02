add_library(purple_video STATIC enlarge_video.cpp thp.cpp thp_file.cpp video_enlarger.cpp video_file.cpp video_player.cpp)
target_include_directories(purple_video PUBLIC ${PROJECT_SOURCE_DIR}/src)
# Videos are in Windows, except in some editions. There the game has to start too, so it only asks for them when needed.
target_link_libraries(purple_video PUBLIC purple_formats
                      PRIVATE mfplat mfreadwrite mfuuid delayimp d3d12 dxgi purple_warnings)
target_link_options(purple_video INTERFACE /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll)
include(${PROJECT_SOURCE_DIR}/cmake/Shaders.cmake)
purple_add_shader(purple_video shaders/enlarge_video.hlsl bend_negative compute)
purple_add_shader(purple_video shaders/enlarge_video.hlsl add_detail compute)
purple_add_shader(purple_video shaders/enlarge_video.hlsl finish compute)
