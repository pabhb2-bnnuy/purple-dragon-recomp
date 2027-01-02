add_library(purple_presence STATIC discord_link.cpp discord_message.cpp)
target_include_directories(purple_presence PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(purple_presence PRIVATE purple_warnings)
