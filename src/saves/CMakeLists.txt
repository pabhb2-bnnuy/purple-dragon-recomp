add_library(ember_saves STATIC memory_card.cpp)
target_include_directories(ember_saves PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(ember_saves PRIVATE ember_warnings)
