# Portable core: pure standard C++ modules shared with the Windows app.
# Linux/macOS CI builds and tests these; the UI, Luau sandbox DLL, injector and
# WinHTTP updater are Windows-only (see docs/BUILD.md).
add_library(caesium-portable STATIC
    ../src/agent.cpp
    ../src/common/json.cpp
    ../src/common/frame.cpp
    ../src/common/version.cpp
    ../src/common/lint.cpp
    ../src/common/color.cpp
    ../src/common/complete.cpp
    ../src/common/inlay.cpp
    ../src/common/workspace_symbols.cpp
    ../src/common/call_hierarchy.cpp
    ../src/common/streamer.cpp
    ../src/common/roblox_api.cpp
    ../src/common/roblox_api_data.cpp
    ../src/common/replace.cpp
    ../src/common/search.cpp
    ../src/common/workspace_search.cpp
    ../src/common/indent_guides.cpp
    ../src/common/type_defs.cpp
    ../src/common/require_links.cpp
    ../src/common/regex.cpp
    ../src/common/occurrences.cpp
    ../src/common/todos.cpp
    ../src/common/nav.cpp
    ../src/common/recent.cpp
    ../src/common/outfmt.cpp
    ../src/common/editops.cpp
    ../src/common/settings_io.cpp
    ../src/common/signature.cpp
    ../src/common/update_feed.cpp

    ../src/common/workspace_presets.cpp
    ../src/common/transform_history.cpp
    ../src/common/runqueue.cpp
    ../src/common/bookmarks.cpp
    ../src/common/outline.cpp
    ../src/common/caseops.cpp
    ../src/common/docstats.cpp
    ../src/common/encoding.cpp
    ../src/common/queue_history.cpp
    ../src/common/scripthub.cpp
    ../src/common/sunc.cpp
    ../src/common/luau_format.cpp
    ../src/common/colors.cpp
    ../src/common/brackets.cpp
    ../src/common/minimap.cpp
    ../src/common/luau_tokens.cpp
    ../src/common/symbols.cpp
    ../src/common/sighelp.cpp)

target_include_directories(caesium-portable PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(caesium-portable PUBLIC CAESIUM_VERSION="${PROJECT_VERSION}")
target_compile_features(caesium-portable PUBLIC cxx_std_20)

if(NOT MSVC)
    target_compile_options(caesium-portable PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CAESIUM_BUILD_TESTS)
    add_executable(test-portable ../tests/main.cpp ../tests/test_portable.cpp)
    target_link_libraries(test-portable PRIVATE caesium-portable)
    target_compile_definitions(test-portable PRIVATE CAESIUM_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    if(NOT MSVC)
        target_compile_options(test-portable PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME portable COMMAND test-portable)
endif()
