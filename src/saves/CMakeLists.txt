add_library(purple_saves STATIC memory_card.cpp save_texts.cpp)
target_include_directories(purple_saves PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(purple_saves PRIVATE purple_warnings)
