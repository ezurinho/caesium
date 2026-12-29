add_executable(test-common main.cpp test_common.cpp)
target_link_libraries(test-common PRIVATE caesium-common ws2_32)
target_compile_definitions(test-common PRIVATE CAESIUM_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME common COMMAND test-common)

add_executable(test-vm-hook main.cpp test_vm_hook.cpp ${PROJECT_SOURCE_DIR}/src/core/vm_hook.cpp)
target_include_directories(test-vm-hook PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(test-vm-hook PRIVATE caesium-common psapi)
add_test(NAME vm-hook COMMAND test-vm-hook)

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
    # Pool-path stand-in: owns a real thread pool and never runs code in the
    # main module. The test sets CAESIUM_POOL_ONLY=1 so only the TP_DIRECT
    # callback path can map the core.
    add_executable(inject-target-pool inject_target_pool.cpp)
    # Payload whose DllMain throws and catches a C++ exception: proves the
    # mapper registers the mapped image's .pdata with RtlAddFunctionTable.
    add_library(inject-seh-payload SHARED inject_seh_payload.cpp)
    set_property(TARGET inject-seh-payload PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set_target_properties(inject-seh-payload PROPERTIES PREFIX "" OUTPUT_NAME "inject-seh-payload")
    # Payload that imports ProcessPrng from bcryptprimitives.dll. The
    # manual-map test forces the advapi32!SystemFunction036 fallback and
    # checks that DllMain ran. The SDK has no bcryptprimitives.lib, so a
    # one-export import library is generated from a .def file.
    set(PRNG_DEF ${CMAKE_CURRENT_BINARY_DIR}/bcryptprimitives.def)
    set(PRNG_LIB ${CMAKE_CURRENT_BINARY_DIR}/bcryptprimitives.lib)
    file(WRITE ${PRNG_DEF} "LIBRARY bcryptprimitives.dll\nEXPORTS\n    ProcessPrng\n")
    add_custom_command(
        OUTPUT ${PRNG_LIB}
        COMMAND ${CMAKE_AR} /nologo /machine:x64 /def:${PRNG_DEF} /out:${PRNG_LIB}
        DEPENDS ${PRNG_DEF}
        VERBATIM)
    add_custom_target(prng-import-lib DEPENDS ${PRNG_LIB})
    add_library(inject-prng-payload SHARED inject_prng_payload.cpp)
    add_dependencies(inject-prng-payload prng-import-lib)
    target_link_libraries(inject-prng-payload PRIVATE ${PRNG_LIB})
    set_property(TARGET inject-prng-payload PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set_target_properties(inject-prng-payload PROPERTIES PREFIX "" OUTPUT_NAME "inject-prng-payload")
    add_dependencies(test-inject caesium-core inject-target-game inject-target-pool inject-seh-payload inject-prng-payload)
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
            $<TARGET_FILE:inject-target-pool>
            $<TARGET_FILE_DIR:test-inject>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:inject-seh-payload>
            $<TARGET_FILE_DIR:test-inject>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:inject-prng-payload>
            $<TARGET_FILE_DIR:test-inject>)
    add_test(NAME inject COMMAND test-inject)
endif()
add_executable(test-portable main.cpp test_portable.cpp)
target_link_libraries(test-portable PRIVATE caesium-common)
target_include_directories(test-portable PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(test-portable PRIVATE CAESIUM_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME portable COMMAND test-portable)
add_executable(test-ui main.cpp test_ui_fx.cpp)
target_include_directories(test-ui PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(test-ui PRIVATE caesium-common)
add_test(NAME ui-fx COMMAND test-ui)

# Update-apply test: runs the generated installer script against a temp
# folder. update-helper.exe stands in for caesium.exe and writes the ok
# marker when the test asks for it.
add_executable(update-helper WIN32 update_helper.cpp)
add_executable(test-update main.cpp test_update.cpp)
target_include_directories(test-update PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(test-update PRIVATE caesium-common)
add_dependencies(test-update update-helper)
add_custom_command(TARGET test-update POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:update-helper>
        $<TARGET_FILE_DIR:test-update>)
add_test(NAME update-apply COMMAND test-update)
