add_executable(emberwing
  main.cpp call_counter.cpp display.cpp driver.cpp frame_times.cpp input.cpp options_page.cpp path.cpp
  settings_file.cpp speaker.cpp)
target_link_libraries(emberwing PRIVATE ember_game ember_graphics ember_runtime ember_warnings)
target_sources(emberwing PRIVATE ${PROJECT_SOURCE_DIR}/cmake/utf8.manifest)
target_compile_options(emberwing PRIVATE /EHc-)
target_compile_definitions(emberwing PRIVATE _CRT_SECURE_NO_WARNINGS)
