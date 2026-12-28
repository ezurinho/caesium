add_library(caesium-core SHARED
    dllmain.cpp
    exports.cpp
    engine.cpp
    sandbox_runtime.cpp
    player_bridge.cpp
    vm_hook.cpp
    sunc_lib.cpp
    sunc_bind.cpp
    luau_native.cpp
    luau_decompile.cpp
    caesium-core.def)

target_include_directories(caesium-core PRIVATE
    ${PROJECT_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}/_deps/luau-src/VM/include
    ${CMAKE_BINARY_DIR}/_deps/luau-src/VM/src
    ${CMAKE_BINARY_DIR}/_deps/luau-src/Compiler/include
    ${CMAKE_BINARY_DIR}/_deps/luau-src/Bytecode/include
    ${CMAKE_BINARY_DIR}/_deps/luau-src/Common/include)

target_compile_definitions(caesium-core PRIVATE CAESIUM_CORE_EXPORTS)
target_link_libraries(caesium-core PRIVATE
    caesium-common
    Luau.VM
    Luau.Compiler
    psapi)

set_target_properties(caesium-core PROPERTIES PREFIX "" OUTPUT_NAME "caesium-core")
