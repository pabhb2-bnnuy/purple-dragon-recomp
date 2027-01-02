add_executable(purple-dragon-recomp
  main.cpp call_counter.cpp display.cpp driver.cpp frame_times.cpp icon_painter.cpp input.cpp options_page.cpp path.cpp prepare.cpp
  settings_file.cpp speaker.cpp texture_maker.cpp upscaler.cpp video_maker.cpp)
target_link_libraries(purple-dragon-recomp PRIVATE purple_game purple_graphics purple_textures purple_video purple_runtime purple_warnings)
target_sources(purple-dragon-recomp PRIVATE ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
target_compile_options(purple-dragon-recomp PRIVATE /EHc-)
purple_copy_fsr(purple-dragon-recomp)
purple_copy_upscaler(purple-dragon-recomp)
target_compile_definitions(purple-dragon-recomp PRIVATE _CRT_SECURE_NO_WARNINGS)
