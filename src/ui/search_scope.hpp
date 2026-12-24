#pragma once

namespace cae::ui::scope {

// Every word the find and replace modals show for one search scope: the open
// tabs or the .lua and .luau files in the workspace folder on disk.
struct SearchLabels {
    const char* title;
    const char* input_hint;
    const char* replace_hint;
    const char* replace_tip;
    const char* empty_title;
    const char* empty_sub;
    const char* footer;
    const char* replace_title;
    const char* replace_subtitle;
    const char* apply_note;
    const char* unit_single;
    const char* unit_plural;
    const char* empty_status;
    const char* no_files;
};

constexpr SearchLabels labels_for(bool workspace) {
    if (workspace) {
        return {
            "Find in workspace files",
            "type a word to find in every workspace file",
            "replace with (replace all rewrites every workspace file)",
            "preview and replace every match in every workspace file",
            "search every workspace file",
            "every .lua and .luau file in the workspace folder is scanned",
            "\xe2\x86\x91\xe2\x86\x93 move \xc2\xb7 Enter jump \xc2\xb7 replace all previews every workspace file \xc2\xb7 Esc close",
            "Replace in workspace files",
            "replace in workspace files",
            "apply all rewrites every workspace file",
            "file",
            "files",
            "type to search every workspace file",
            "no .lua or .luau files in the workspace folder",
        };
    }
    return {
        "Find in all tabs",
        "type a word to find in every open tab",
        "replace with (replace all rewrites every open tab)",
        "preview and replace every match in every open tab",
        "search every open tab",
        "the active tab and every other open tab are scanned",
        "\xe2\x86\x91\xe2\x86\x93 move \xc2\xb7 Enter jump \xc2\xb7 replace all previews every open tab \xc2\xb7 Esc close",
        "Replace in all tabs",
        "replace in all open tabs",
        "apply all rewrites every open tab",
        "tab",
        "tabs",
        "type to search every open tab",
        "no open tabs to search",
    };
}

} // namespace cae::ui::scope
