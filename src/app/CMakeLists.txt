add_executable(purple-dragon-recomp
  main.cpp call_counter.cpp display.cpp driver.cpp frame_times.cpp icon_painter.cpp input.cpp options_page.cpp
  pad_shaker.cpp path.cpp settings_file.cpp speaker.cpp)
target_link_libraries(purple-dragon-recomp PRIVATE purple_game purple_graphics purple_presence purple_textures purple_video purple_runtime purple_warnings)
target_sources(purple-dragon-recomp PRIVATE icon.rc ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
set_source_files_properties(icon.rc PROPERTIES OBJECT_DEPENDS ${PROJECT_SOURCE_DIR}/assets/icon.ico)
target_compile_options(purple-dragon-recomp PRIVATE /EHc-)
purple_copy_fsr(purple-dragon-recomp)
target_compile_definitions(purple-dragon-recomp PRIVATE _CRT_SECURE_NO_WARNINGS)
