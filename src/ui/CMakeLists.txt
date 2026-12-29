add_executable(caesium WIN32
    caesium.rc
    main.cpp
    app.cpp
    app_util.cpp
    app_hub.cpp
    app_palette.cpp
    app_agent.cpp
    app_editor.cpp
    look.cpp
    theme.cpp
    tabs.cpp
    updates.cpp)

target_include_directories(caesium PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(caesium PRIVATE
    caesium-common
    caesium-inject
    imgui
    imgui_texteditor
    d3d11
    dxgi
    dwmapi
    comdlg32
    shell32
    ole32
    windowscodecs)

set_target_properties(caesium PROPERTIES PREFIX "" OUTPUT_NAME "caesium")
