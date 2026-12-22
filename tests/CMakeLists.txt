add_executable(test-common main.cpp test_common.cpp)
target_link_libraries(test-common PRIVATE caesium-common ws2_32)
target_compile_definitions(test-common PRIVATE CAESIUM_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME common COMMAND test-common)

if(TARGET caesium-core)
    add_executable(test-core-e2e main.cpp test_core_e2e.cpp)
    target_link_libraries(test-core-e2e PRIVATE caesium-common)
    add_dependencies(test-core-e2e caesium-core)
    add_custom_command(TARGET test-core-e2e POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:caesium-core>
            $<TARGET_FILE_DIR:test-core-e2e>)
    add_test(NAME core-e2e COMMAND test-core-e2e)
endif()

if(TARGET caesium-inject)
    add_executable(test-inject main.cpp test_inject.cpp test_manual_map.cpp test_hyperion_guard.cpp)
    target_link_libraries(test-inject PRIVATE caesium-common caesium-inject)
    add_dependencies(test-inject caesium-core)
    add_executable(inject-target inject_target.cpp)
    # Static CRT target with no GUI or network libraries loaded: the mapper
    # must map MSVCP140, VCRUNTIME140, ucrtbase, winhttp and bcrypt itself.
    add_executable(inject-target-bare inject_target_bare.cpp)
    set_property(TARGET inject-target-bare PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    # Hijack-path stand-in: its threads wait in ntdll and burst in the main
    # module; the test sets CAESIUM_HIJACK_ONLY=1 so the injector takes the
    # Hyperion path (no CreateRemoteThread, polling hijack only).
    add_executable(inject-target-game inject_target_game.cpp)
    # Payload whose DllMain throws and catches a C++ exception: proves the
    # mapper registers the mapped image's .pdata with RtlAddFunctionTable.
    add_library(inject-seh-payload SHARED inject_seh_payload.cpp)
    set_property(TARGET inject-seh-payload PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set_target_properties(inject-seh-payload PROPERTIES PREFIX "" OUTPUT_NAME "inject-seh-payload")
    add_dependencies(test-inject caesium-core inject-target-game inject-seh-payload)
    add_custom_command(TARGET test-inject POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:caesium-core>
            $<TARGET_FILE_DIR:test-inject>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:inject-target>
            $<TARGET_FILE_DIR:test-inject>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:inject-target-bare>
            $<TARGET_FILE_DIR:test-inject>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:inject-target-game>
            $<TARGET_FILE_DIR:test-inject>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:inject-seh-payload>
            $<TARGET_FILE_DIR:test-inject>)
    add_test(NAME inject COMMAND test-inject)
endif()
add_executable(test-portable main.cpp test_portable.cpp)
target_link_libraries(test-portable PRIVATE caesium-common)
target_include_directories(test-portable PRIVATE ${PROJECT_SOURCE_DIR}/src)
add_test(NAME portable COMMAND test-portable)
add_executable(test-ui main.cpp test_ui_fx.cpp)
target_include_directories(test-ui PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(test-ui PRIVATE caesium-common)
add_test(NAME ui-fx COMMAND test-ui)
