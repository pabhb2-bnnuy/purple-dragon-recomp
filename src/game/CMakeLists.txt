# Functions of the game that we have written again, as readable C++.
add_library(ember_game STATIC
  cutscene_skip.cpp main_loop.cpp menu_files.cpp mouse_camera.cpp pc_menu.cpp picture.cpp spyro_speed.cpp
  trails.cpp)
target_link_libraries(ember_game PUBLIC ember_core ember_runtime PRIVATE ember_formats ember_warnings)
if(MSVC)
  target_compile_options(ember_game PRIVATE /EHc-)
endif()
