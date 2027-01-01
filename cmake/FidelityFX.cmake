# AMD's library for FSR, which works with any brand of graphics card. It is under the MIT license, and
# AMD asks games to use it already built and signed. The game starts without it, but has no FSR.
set(FSR_FOLDER ${CMAKE_BINARY_DIR}/_deps/fidelityfx)

function(fetch_fsr path hash as)
  set(file ${FSR_FOLDER}/${as})
  if(EXISTS ${file})
    file(SHA256 ${file} found)
    if(found STREQUAL hash)
      return()
    endif()
  endif()
  file(DOWNLOAD https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v1.1.4/${path}
       ${file} EXPECTED_HASH SHA256=${hash} TLS_VERIFY ON)
endfunction()

fetch_fsr(PrebuiltSignedDLL/amd_fidelityfx_dx12.dll
  12a5081257ec95b0b53ad51b4a87fb3c03f97fe0bbb59f9496968f8d50ef93a6 amd_fidelityfx_dx12.dll)
fetch_fsr(LICENSE.txt
  82cf74fc23885107c7f69249ac3f1dac55898ff68320eb2c753984cae6b2d78a amd_fidelityfx_license.txt)
foreach(header
    "ffx_api.h 408b4203545e8299ed188fbb1d9ddfe0932b73ea6e8b14fe10edcf1f45771561"
    "ffx_api_loader.h 7be51b7bf1e640b84c0c7f22a9db50a6816debce3755b51224e56c89501659c3"
    "ffx_api_types.h dee2782813d22047c068e0fb27d1347324f8ce79d280a4672848b3b294cb12fe"
    "ffx_framegeneration.h 344936dccf49267d4421d1d74dc6db617d0a83c5a9f5991841325e812a38f127"
    "ffx_upscale.h 1155bcdcea9c10e6a95507bc9422ca062a853ac84250f0b09a637a66836b3ac1"
    "dx12/ffx_api_dx12.h 215804fba316acb81d2c463b6bbce36c53cc63465c15b8c9858554c8111fae24")
  separate_arguments(header)
  list(GET header 0 name)
  list(GET header 1 hash)
  fetch_fsr(ffx-api/include/ffx_api/${name} ${hash} ffx_api/${name})
endforeach()

add_library(fidelityfx INTERFACE)
target_include_directories(fidelityfx SYSTEM INTERFACE ${FSR_FOLDER}/ffx_api)

# Puts the library, and its license, next to a program.
function(purple_copy_fsr target)
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FSR_FOLDER}/amd_fidelityfx_dx12.dll
            ${FSR_FOLDER}/amd_fidelityfx_license.txt $<TARGET_FILE_DIR:${target}>
    VERBATIM)
endfunction()
