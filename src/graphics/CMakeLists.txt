add_library(purple_gx STATIC gx_commands.cpp gx_motion.cpp gx_thread.cpp)
target_include_directories(purple_gx PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(purple_gx PRIVATE purple_core purple_warnings)

if(PURPLE_BUILD_APP)
  include(${PROJECT_SOURCE_DIR}/cmake/Shaders.cmake)
  add_library(purple_graphics STATIC
    fsr.cpp gpu_tools.cpp gx_effects.cpp gx_pipelines.cpp gx_renderer.cpp gx_scene.cpp gx_sender.cpp 
    shader_compiler.cpp texture_stock.cpp)
  purple_add_shader_source(purple_graphics shaders/gx.hlsl)
  purple_add_shader(purple_graphics shaders/gx.hlsl vertex_main vertex)
  purple_add_shader(purple_graphics shaders/gx.hlsl pixel_main pixel)
  purple_add_shader(purple_graphics shaders/gx.hlsl logic_main pixel)
  purple_add_shader(purple_graphics shaders/copy.hlsl vertex_main vertex)
  purple_add_shader(purple_graphics shaders/copy.hlsl pixel_main pixel)
  purple_add_shader(purple_graphics shaders/copy.hlsl show_main pixel)
  purple_add_shader(purple_graphics shaders/copy.hlsl fill_main pixel)
  purple_add_shader(purple_graphics shaders/motion.hlsl still_main pixel)
  purple_add_shader(purple_graphics shaders/motion.hlsl moving_vertex vertex)
  purple_add_shader(purple_graphics shaders/motion.hlsl moving_pixel pixel)
  purple_add_shader(purple_graphics shaders/effects.hlsl distance_main pixel)
  purple_add_shader(purple_graphics shaders/effects.hlsl many_distance_main pixel)
  purple_add_shader(purple_graphics shaders/effects.hlsl shadow_main pixel)
  purple_add_shader(purple_graphics shaders/effects.hlsl smooth_main pixel)
  purple_add_shader(purple_graphics shaders/effects.hlsl shade_main pixel)
  target_link_libraries(purple_graphics
    PUBLIC purple_core purple_gx purple_formats SDL3::SDL3-static
    PRIVATE purple_warnings fidelityfx
  )
endif()
