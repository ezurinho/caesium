add_library(caesium-inject STATIC inject.cpp pe_map.cpp manual_map.cpp hyperion_guard.cpp)
target_include_directories(caesium-inject PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(caesium-inject PUBLIC psapi)
