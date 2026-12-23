cmake_minimum_required(VERSION 3.24)

project(caesium VERSION 0.107.0 LANGUAGES CXX)

option(CAESIUM_BUILD_TESTS "Build the test suites" OFF)

if(NOT WIN32)
    enable_testing()
    add_subdirectory(portable)
    return()
endif()


set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

if(MSVC)
    # The .rc resource script compiles the application icon into caesium.exe.
    enable_language(RC)
    add_compile_options(/W4 /permissive- /utf-8 /Zc:__cplusplus /MP)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    add_link_options(/DYNAMICBASE /NXCOMPAT)
endif()

enable_testing()

include(FetchContent)

# Luau is the VM the sandbox runs scripts in. The Player bridge never links it:
# there the executor borrows Roblox's own lua_State.
set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_WEB OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    luau
    GIT_REPOSITORY https://github.com/roblox/luau.git
    GIT_TAG 0.750
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(luau)

if(NOT TARGET Luau.VM OR NOT TARGET Luau.Compiler)
    message(FATAL_ERROR "Luau build did not produce Luau.VM / Luau.Compiler")
endif()

# Dear ImGui has no root CMake project, so fetch the archive and compile the
# files this project uses. v1.93.1 is pinned; bump it deliberately.
set(CAESIUM_DEPS ${CMAKE_BINARY_DIR}/deps)
set(IMGUI_VERSION v1.93.1)
set(IMGUI_SOURCE_DIR ${CAESIUM_DEPS}/imgui-1.93.1)
if(NOT EXISTS ${IMGUI_SOURCE_DIR}/imgui.cpp)
    file(MAKE_DIRECTORY ${CAESIUM_DEPS})
    set(IMGUI_ARCHIVE ${CAESIUM_DEPS}/imgui-${IMGUI_VERSION}.tar.gz)
    file(DOWNLOAD
        https://github.com/ocornut/imgui/archive/refs/tags/${IMGUI_VERSION}.tar.gz
        ${IMGUI_ARCHIVE}
        STATUS IMGUI_DOWNLOAD
        TLS_VERIFY ON)
    list(GET IMGUI_DOWNLOAD 0 IMGUI_STATUS)
    if(NOT IMGUI_STATUS EQUAL 0)
        message(FATAL_ERROR "Dear ImGui download failed: ${IMGUI_DOWNLOAD}")
    endif()
    file(ARCHIVE_EXTRACT INPUT ${IMGUI_ARCHIVE} DESTINATION ${CAESIUM_DEPS})
endif()
if(NOT EXISTS ${IMGUI_SOURCE_DIR}/imgui.cpp)
    message(FATAL_ERROR "Dear ImGui sources not found in ${IMGUI_SOURCE_DIR}")
endif()

add_library(imgui STATIC
    ${IMGUI_SOURCE_DIR}/imgui.cpp
    ${IMGUI_SOURCE_DIR}/imgui_draw.cpp
    ${IMGUI_SOURCE_DIR}/imgui_tables.cpp
    ${IMGUI_SOURCE_DIR}/imgui_widgets.cpp
    ${IMGUI_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
    ${IMGUI_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    ${IMGUI_SOURCE_DIR}/backends/imgui_impl_win32.cpp)
target_include_directories(imgui PUBLIC
    ${IMGUI_SOURCE_DIR}
    ${IMGUI_SOURCE_DIR}/backends
    ${IMGUI_SOURCE_DIR}/misc/cpp)
target_compile_features(imgui PUBLIC cxx_std_17)
target_link_libraries(imgui PUBLIC d3d11 dxgi dwmapi)

# Syntax-highlighted editor widget. Pinned to the commit that works with
# ImGui 1.93; it has no CMake project so its two files are compiled here.
set(CAESIUM_EDITOR_REV ca2f9f1462e3b60e56351bc466acda448c5ea50d)
set(EDITOR_SOURCE_DIR ${CAESIUM_DEPS}/ImGuiColorTextEdit-${CAESIUM_EDITOR_REV})
if(NOT EXISTS ${EDITOR_SOURCE_DIR}/TextEditor.cpp)
    file(MAKE_DIRECTORY ${CAESIUM_DEPS})
    set(EDITOR_ARCHIVE ${CAESIUM_DEPS}/imgui-colortextedit-${CAESIUM_EDITOR_REV}.tar.gz)
    file(DOWNLOAD
        https://github.com/BalazsJako/ImGuiColorTextEdit/archive/${CAESIUM_EDITOR_REV}.tar.gz
        ${EDITOR_ARCHIVE}
        STATUS EDITOR_DOWNLOAD
        TLS_VERIFY ON)
    list(GET EDITOR_DOWNLOAD 0 EDITOR_STATUS)
    if(NOT EDITOR_STATUS EQUAL 0)
        message(FATAL_ERROR "ImGuiColorTextEdit download failed: ${EDITOR_DOWNLOAD}")
    endif()
    file(ARCHIVE_EXTRACT INPUT ${EDITOR_ARCHIVE} DESTINATION ${CAESIUM_DEPS})
endif()
if(NOT EXISTS ${EDITOR_SOURCE_DIR}/TextEditor.cpp)
    message(FATAL_ERROR "TextEditor sources not found in ${EDITOR_SOURCE_DIR}")
endif()

add_library(imgui_texteditor STATIC
    ${EDITOR_SOURCE_DIR}/TextEditor.cpp)
target_include_directories(imgui_texteditor PUBLIC ${EDITOR_SOURCE_DIR})
target_link_libraries(imgui_texteditor PUBLIC imgui)
target_compile_features(imgui_texteditor PUBLIC cxx_std_17)

add_subdirectory(src/common)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/core/CMakeLists.txt)
    add_subdirectory(src/core)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/inject/CMakeLists.txt)
    add_subdirectory(src/inject)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/injector/CMakeLists.txt)
    add_subdirectory(src/injector)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/sandbox/CMakeLists.txt)
    add_subdirectory(src/sandbox)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/CMakeLists.txt)
    add_subdirectory(src/ui)
endif()

if(CAESIUM_BUILD_TESTS)
    add_subdirectory(tests)
endif()
