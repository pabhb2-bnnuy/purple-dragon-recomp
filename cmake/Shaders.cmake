# Compiles shaders during the build with the compiler that comes with the Windows SDK.
#   purple_add_shader(target file.hlsl entry_point vertex|pixel|compute)
# Then: #include "shaders/<file>_<entry_point>.h", which defines k_<file>_<entry_point>.
find_program(DXC dxc REQUIRED)

function(purple_add_shader target file entry kind)
  cmake_path(GET file STEM name)
  cmake_path(ABSOLUTE_PATH file NORMALIZE OUTPUT_VARIABLE source)
  cmake_path(GET source PARENT_PATH source_folder)
  file(GLOB includes CONFIGURE_DEPENDS ${source_folder}/*.hlsli)
  set(folder ${CMAKE_CURRENT_BINARY_DIR}/shaders)
  file(MAKE_DIRECTORY ${folder})
  string(SUBSTRING ${kind} 0 1 letter)
  set(header ${folder}/${name}_${entry}.h)
  add_custom_command(
    OUTPUT ${header}
    COMMAND ${DXC} -nologo -WX -T ${letter}s_6_0 -E ${entry} -Vn k_${name}_${entry} -Fh ${header}
            ${source}
    DEPENDS ${source} ${includes}
    VERBATIM
  )
  target_sources(${target} PRIVATE ${header})
  target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
endfunction()

# Makes the text itself part of the program, to compile it while it runs.
#   purple_add_shader_source(target file.hlsl)
# Then: #include "shaders/<file>_source.h", which defines k_<file>_source.
function(purple_add_shader_source target file)
  cmake_path(GET file STEM name)
  cmake_path(ABSOLUTE_PATH file NORMALIZE OUTPUT_VARIABLE source)
  cmake_path(GET source PARENT_PATH source_folder)
  file(GLOB includes CONFIGURE_DEPENDS ${source_folder}/*.hlsli)
  set(header ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}_source.h)
  add_custom_command(
    OUTPUT ${header}
    COMMAND ${CMAKE_COMMAND} -D source=${source} -D header=${header} -D name=k_${name}_source
            -P ${PROJECT_SOURCE_DIR}/cmake/EmbedFile.cmake
    DEPENDS ${source} ${includes} ${PROJECT_SOURCE_DIR}/cmake/EmbedFile.cmake
    VERBATIM
  )
  target_sources(${target} PRIVATE ${header})
endfunction()
