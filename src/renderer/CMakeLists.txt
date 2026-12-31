# Shaders are compiled at build time with the compiler that comes with the Windows SDK.
find_program(DXC dxc REQUIRED)
set(shader ${CMAKE_CURRENT_SOURCE_DIR}/shaders/model.hlsl)
set(generated ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${generated})
foreach(stage IN ITEMS vertex pixel)
  string(SUBSTRING ${stage} 0 1 letter)
  add_custom_command(
    OUTPUT ${generated}/model_${stage}.h
    COMMAND ${DXC} -nologo -WX -T ${letter}s_6_0 -E ${stage}_main -Vn k_model_${stage}
            -Fh ${generated}/model_${stage}.h ${shader}
    DEPENDS ${shader}
    VERBATIM
  )
endforeach()

add_library(purple_renderer STATIC
  renderer.cpp
  ${generated}/model_vertex.h
  ${generated}/model_pixel.h
)
target_include_directories(purple_renderer
  PUBLIC ${PROJECT_SOURCE_DIR}/src
  PRIVATE ${CMAKE_CURRENT_BINARY_DIR}
)
target_link_libraries(purple_renderer
  PUBLIC purple_core purple_formats SDL3::SDL3-static
  PRIVATE purple_warnings
)
