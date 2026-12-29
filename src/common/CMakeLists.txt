add_library(caesium-common STATIC
    ${PROJECT_SOURCE_DIR}/src/agent.cpp
    json.cpp
    frame.cpp
    pipe.cpp
    version.cpp
    sha256.cpp
    paths.cpp
    signature.cpp
    http.cpp
    lint.cpp
    color.cpp
    complete.cpp
    inlay.cpp
    workspace_symbols.cpp
    call_hierarchy.cpp
    streamer.cpp
    roblox_api.cpp
    roblox_api_data.cpp
    replace.cpp
    search.cpp
    workspace_search.cpp
    indent_guides.cpp
    type_defs.cpp
    require_links.cpp
    regex.cpp
    occurrences.cpp
    todos.cpp
    nav.cpp
    recent.cpp
    outfmt.cpp
    editops.cpp
    autoexec.cpp
    settings_io.cpp
    update_feed.cpp

    workspace_presets.cpp
    transform_history.cpp
    runqueue.cpp
    bookmarks.cpp
    outline.cpp
    caseops.cpp
    docstats.cpp
    encoding.cpp
    queue_history.cpp
    scripthub.cpp
    sunc.cpp
    offsets_feed.cpp
    luau_format.cpp
    colors.cpp
    brackets.cpp
    minimap.cpp
    luau_tokens.cpp
    symbols.cpp
    sighelp.cpp)

target_include_directories(caesium-common PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(caesium-common PUBLIC CAESIUM_VERSION="${PROJECT_VERSION}")
target_link_libraries(caesium-common PUBLIC bcrypt advapi32)  # 1.94: winhttp loads dynamically (src/common/http.cpp)
