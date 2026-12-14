add_executable(caesium-sandbox main.cpp)
target_include_directories(caesium-sandbox PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(caesium-sandbox PRIVATE caesium-common)
add_dependencies(caesium-sandbox caesium-core)
add_custom_command(TARGET caesium-sandbox POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:caesium-core>
        $<TARGET_FILE_DIR:caesium-sandbox>)

set_target_properties(caesium-sandbox PROPERTIES PREFIX "" OUTPUT_NAME "caesium-sandbox")
