add_library(ember_gx STATIC gx_commands.cpp gx_thread.cpp)
target_include_directories(ember_gx PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ember_gx PRIVATE ember_warnings)

if(EMBER_BUILD_APP)
  include(${PROJECT_SOURCE_DIR}/cmake/Shaders.cmake)
  add_library(ember_graphics STATIC
    gpu_tools.cpp gx_pipelines.cpp gx_renderer.cpp gx_sender.cpp shader_compiler.cpp)
  ember_add_shader_source(ember_graphics shaders/gx.hlsl)
  ember_add_shader(ember_graphics shaders/gx.hlsl vertex_main vertex)
  ember_add_shader(ember_graphics shaders/gx.hlsl pixel_main pixel)
  ember_add_shader(ember_graphics shaders/gx.hlsl logic_main pixel)
  ember_add_shader(ember_graphics shaders/copy.hlsl vertex_main vertex)
  ember_add_shader(ember_graphics shaders/copy.hlsl pixel_main pixel)
  ember_add_shader(ember_graphics shaders/copy.hlsl show_main pixel)
  ember_add_shader(ember_graphics shaders/copy.hlsl fill_main pixel)
  target_link_libraries(ember_graphics
    PUBLIC ember_core ember_gx ember_formats SDL3::SDL3-static
    PRIVATE ember_warnings
  )
endif()
