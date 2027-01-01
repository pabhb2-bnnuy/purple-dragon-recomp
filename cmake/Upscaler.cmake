# What makes the large textures and videos, once, on the player's PC: a program that runs a model on any graphics card,
# HDcube, a model for GameCube and Wii textures, and one for videos that comes with the program, from Real-ESRGAN. All
# can be passed on with their licenses, and as they are. The game starts without them, but has nothing in HD, unless it
# is already made.
set(UPSCALER_FOLDER ${CMAKE_BINARY_DIR}/_deps/upscaler)

function(fetch_upscaler url hash as)
  set(file ${UPSCALER_FOLDER}/${as})
  if(EXISTS ${file})
    file(SHA256 ${file} found)
    if(found STREQUAL hash)
      return()
    endif()
  endif()
  message(STATUS "Downloading ${url}")
  file(DOWNLOAD ${url} ${file} EXPECTED_HASH SHA256=${hash} TLS_VERIFY ON)
endfunction()

fetch_upscaler(https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip
  abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d program.zip)
fetch_upscaler(https://raw.githubusercontent.com/xinntao/Real-ESRGAN-ncnn-vulkan/cfb9d62f8e404ae8a554a1c81a8c79a4ddf70132/LICENSE
  5abb941454de437b0e90d78dcb72e3688f74e14bcd4e24393273cb5cd0e9c937 realesrgan-ncnn-vulkan-license.txt)
fetch_upscaler(https://github.com/Venomalia/HDcube/releases/download/3.0/4xHDcube3_500_fp16.ncnn.zip
  3231450f007a8f6747b93631a2453f9a9a0c2190d1d4a2f96b9b48b3fe1ee272 hdcube.zip)
fetch_upscaler(https://raw.githubusercontent.com/Venomalia/HDcube/dbbe8c0fbf348ddf032da8391f367e615e538ca1/LICENSE
  c04ef6a59c90d51a1ffa66bc8711ba455130e4e3ace7e68ffa4e1865c21d6136 hdcube-license.txt)
if(NOT EXISTS ${UPSCALER_FOLDER}/program/models/realesr-animevideov3-x3.bin)
  file(ARCHIVE_EXTRACT INPUT ${UPSCALER_FOLDER}/program.zip DESTINATION ${UPSCALER_FOLDER}/program
    PATTERNS realesrgan-ncnn-vulkan.exe vcomp140.dll *realesr-animevideov3-x3.*)
endif()
if(NOT EXISTS ${UPSCALER_FOLDER}/hdcube/fp16.bin)
  file(ARCHIVE_EXTRACT INPUT ${UPSCALER_FOLDER}/hdcube.zip DESTINATION ${UPSCALER_FOLDER}/hdcube)
endif()

# Puts them, and their licenses, in a folder next to a program. The upscaler only looks for models in a folder with
# that name.
function(purple_copy_upscaler target)
  set(to $<TARGET_FILE_DIR:${target}>/upscaler)
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${to}/models
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${UPSCALER_FOLDER}/program/realesrgan-ncnn-vulkan.exe ${UPSCALER_FOLDER}/program/vcomp140.dll
            ${UPSCALER_FOLDER}/realesrgan-ncnn-vulkan-license.txt ${to}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${UPSCALER_FOLDER}/hdcube/fp16.bin ${UPSCALER_FOLDER}/hdcube/fp16.param
            ${UPSCALER_FOLDER}/program/models/realesr-animevideov3-x3.bin
            ${UPSCALER_FOLDER}/program/models/realesr-animevideov3-x3.param
            ${PROJECT_SOURCE_DIR}/cmake/realesrgan-license.txt
            ${UPSCALER_FOLDER}/hdcube-license.txt ${to}/models
    VERBATIM)
endfunction()
