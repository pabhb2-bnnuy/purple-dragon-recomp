# Functions of the game that we have written again, as readable C++.
add_library(purple_game STATIC
  button_prompts.cpp cutscene_skip.cpp drawing_marks.cpp far_view.cpp film_camera.cpp finished_jump.cpp
  ground_marks.cpp lights.cpp living_ground.cpp loose_bones.cpp main_loop.cpp menu_files.cpp pc_menu.cpp
  picture.cpp player_camera.cpp polish.cpp rumble.cpp save_notices.cpp shade_casters.cpp spyro_speed.cpp
  sun.cpp trails.cpp video_watch.cpp whereabouts.cpp wing_trails.cpp)
target_link_libraries(purple_game
  PUBLIC purple_core purple_runtime purple_textures
  PRIVATE purple_formats purple_saves purple_warnings)
if(MSVC)
  target_compile_options(purple_game PRIVATE /EHc-)
endif()
