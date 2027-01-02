# The two models that make the large textures and videos, once, on the player's PC: HDcube, for GameCube and Wii
# textures, and a model for videos from Real-ESRGAN, which comes inside its program. Both can be passed on with their
# licenses, and as they are. Without them the game has nothing in HD, unless it is already made.
set(MODELS_FOLDER ${CMAKE_BINARY_DIR}/_deps/models)

function(fetch_model url hash as)
  set(file ${MODELS_FOLDER}/${as})
  if(EXISTS ${file})
    file(SHA256 ${file} found)
    if(found STREQUAL hash)
      return()
    endif()
  endif()
  message(STATUS "Downloading ${url}")
  file(DOWNLOAD ${url} ${file} EXPECTED_HASH SHA256=${hash} TLS_VERIFY ON)
endfunction()

fetch_model(https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip
  abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d program.zip)
fetch_model(https://github.com/Venomalia/HDcube/releases/download/3.0/4xHDcube3_500_fp16.ncnn.zip
  3231450f007a8f6747b93631a2453f9a9a0c2190d1d4a2f96b9b48b3fe1ee272 hdcube.zip)
fetch_model(https://raw.githubusercontent.com/Venomalia/HDcube/dbbe8c0fbf348ddf032da8391f367e615e538ca1/LICENSE
  c04ef6a59c90d51a1ffa66bc8711ba455130e4e3ace7e68ffa4e1865c21d6136 hdcube-license.txt)
# The program itself is not taken out: only its model.
if(NOT EXISTS ${MODELS_FOLDER}/program/models/realesr-animevideov3-x4.bin)
  file(ARCHIVE_EXTRACT INPUT ${MODELS_FOLDER}/program.zip DESTINATION ${MODELS_FOLDER}/program
    PATTERNS *realesr-animevideov3-x4.bin)
endif()
if(NOT EXISTS ${MODELS_FOLDER}/hdcube/fp16.bin)
  file(ARCHIVE_EXTRACT INPUT ${MODELS_FOLDER}/hdcube.zip DESTINATION ${MODELS_FOLDER}/hdcube)
endif()

# Puts them, and their licenses, in a folder next to a program.
function(purple_copy_models target)
  set(to $<TARGET_FILE_DIR:${target}>/models)
  set(copy ${CMAKE_COMMAND} -E copy_if_different)
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${to}
    COMMAND ${copy} ${MODELS_FOLDER}/hdcube/fp16.bin ${to}/hdcube-x4.bin
    COMMAND ${copy} ${MODELS_FOLDER}/program/models/realesr-animevideov3-x4.bin ${to}/realesr-animevideov3.bin
    COMMAND ${copy} ${MODELS_FOLDER}/hdcube-license.txt ${PROJECT_SOURCE_DIR}/cmake/realesrgan-license.txt ${to}
    VERBATIM)
endfunction()
