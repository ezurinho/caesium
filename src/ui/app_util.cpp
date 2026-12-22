#include "ui/app_util.hpp"

#include "common/color.hpp"
#include "common/paths.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace cae::ui {

// The RGB theme hue in degrees. CAESIUM_RGB_AT_MS pins the clock so the render
// harness can capture two frames with different hues; the reduce-motion setting
// freezes the hue at the base blue.
float rgb_hue_now(bool reduce_motion) {
    if (reduce_motion) return 205.0f;
    wchar_t pinned[32] = {};
    const DWORD pinned_len = GetEnvironmentVariableW(L"CAESIUM_RGB_AT_MS", pinned, 32);
    if (pinned_len > 0 && pinned_len < 32) {
        const double ms = _wtof(pinned);
        return cae::rgb_hue_at(ms, 9000.0);
    }
    return cae::rgb_hue_at(static_cast<double>(GetTickCount64()), 9000.0);
}

double now_ms() {
    LARGE_INTEGER frequency{};
    LARGE_INTEGER counter{};
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&counter) ||
        frequency.QuadPart <= 0) {
        return 0.0;
    }
    return static_cast<double>(counter.QuadPart) * 1000.0 /
           static_cast<double>(frequency.QuadPart);
}

std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

std::string ansi(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_ACP, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_ACP, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

// Crash recovery (0.92.0): the recovery-*.lua snapshots the previous session
// left behind, full paths, any order. A directory that will not read comes
// back empty — recovery is best-effort, never a startup failure.
std::vector<std::wstring> recovery_files_in_temp() {
    std::vector<std::wstring> out;
    std::error_code ec;
    const std::filesystem::directory_iterator end;
    for (std::filesystem::directory_iterator it(paths::temp_directory(), ec); !ec && it != end;
         it.increment(ec)) {
        const std::wstring name = it->path().filename().wstring();
        if (name.rfind(L"recovery-", 0) != 0) continue;
        if (name.size() < 4 || name.compare(name.size() - 4, 4, L".lua") != 0) continue;
        out.push_back(it->path().wstring());
    }
    return out;
}

std::wstring current_executable() {
    wchar_t buffer[MAX_PATH * 2] = {};
    const DWORD size = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    return std::wstring(buffer, size);
}

ImVec4 v4(ImU32 value, float alpha) {
    return ImVec4(((value >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f,
                  ((value >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f,
                  ((value >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f, alpha);
}

ImVec4 color_of(const Theme& theme, ThemeField field, float alpha) {
    return v4(theme.color(field), alpha);
}

ImU32 with_alpha(ImU32 value, float alpha) { return ImGui::GetColorU32(v4(value, alpha)); }

void draw_focus_ring(const Theme& theme, bool active) {
    if (!active) return;
    const ImVec2 lo = ImGui::GetItemRectMin();
    const ImVec2 hi = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddRect(ImVec2(lo.x - 1.0f, lo.y - 1.0f), ImVec2(hi.x + 1.0f, hi.y + 1.0f),
                                        with_alpha(theme.color(ThemeField::Accent), 0.85f), 9.0f, 0, 1.5f);
}

ImU32 level_color(const Theme& theme, const std::string& level) {
    if (level == "error") return theme.color(ThemeField::Danger);
    if (level == "warn") return theme.color(ThemeField::Warning);
    if (level == "print") return theme.color(ThemeField::Text);
    return theme.color(ThemeField::Accent);
}

const char* phase_label(UpdateSnapshot::Phase phase) {
    switch (phase) {
    case UpdateSnapshot::Phase::Idle: return "updates";
    case UpdateSnapshot::Phase::Checking: return "checking";
    case UpdateSnapshot::Phase::Current: return "up to date";
    case UpdateSnapshot::Phase::Available: return "update";
    case UpdateSnapshot::Phase::Downloading: return "downloading";
    case UpdateSnapshot::Phase::Ready: return "install";
    case UpdateSnapshot::Phase::Error: return "update error";
    }
    return "updates";
}

ImU32 phase_color(const Theme& theme, UpdateSnapshot::Phase phase) {
    switch (phase) {
    case UpdateSnapshot::Phase::Current:
    case UpdateSnapshot::Phase::Ready: return theme.color(ThemeField::Success);
    case UpdateSnapshot::Phase::Available: return theme.color(ThemeField::Accent);
    case UpdateSnapshot::Phase::Error: return theme.color(ThemeField::Danger);
    case UpdateSnapshot::Phase::Downloading: return theme.color(ThemeField::Warning);
    default: return theme.color(ThemeField::TextFaint);
    }
}

std::string now_text() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02u:%02u:%02u", time.wHour, time.wMinute,
                  time.wSecond);
    return buffer;
}

std::string file_name_utf8(const std::wstring& path) { return utf8(paths::file_name(path)); }

// The editor represents a trailing newline as an extra empty line, so a naive
// GetText round trip grows one blank line per launch. Normalise to a single
// trailing newline so saved files stay stable; whitespace-only documents stay
// empty so a fresh tab is not marked dirty.
std::string normalize_text(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    if (text.empty()) return text;
    text.push_back('\n');
    return text;
}

void draw_section_label(const Theme& theme, const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 4.0f);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

std::string lower_ascii(std::string text) {
    for (char& item : text) {
        if (item >= 'A' && item <= 'Z') item = static_cast<char>(item - 'A' + 'a');
    }
    return text;
}

TextEditor::Coordinates coordinates_for_offset(const std::string& text, size_t offset) {
    TextEditor::Coordinates result;
    offset = std::min(offset, text.size());
    for (size_t i = 0; i < offset; ++i) {
        if (text[i] == '\n') {
            ++result.mLine;
            result.mColumn = 0;
        } else {
            ++result.mColumn;
        }
    }
    return result;
}

size_t offset_for_coordinates(const std::string& text,
                              const TextEditor::Coordinates& coordinates) {
    int line = 0;
    size_t offset = 0;
    while (offset < text.size() && line < coordinates.mLine) {
        if (text[offset] == '\n') ++line;
        ++offset;
    }
    if (offset + static_cast<size_t>(std::max(0, coordinates.mColumn)) > text.size()) {
        return text.size();
    }
    return offset + static_cast<size_t>(std::max(0, coordinates.mColumn));
}

// Cuts a string with "..." until it fits in max_width pixels. keep_tail keeps
// the end (paths, file names); otherwise the start (commands) is kept.
std::string ellipsize_text(const std::string& text, float max_width, bool keep_tail) {
    if (max_width <= 0.0f) return {};
    if (ImGui::CalcTextSize(text.c_str()).x <= max_width) return text;
    std::string out = text;
    auto drop_front = [&]() {
        size_t cut = 1;
        while (cut < out.size() && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) ++cut;
        out.erase(0, cut);
    };
    auto drop_back = [&]() {
        size_t cut = 1;
        while (cut < out.size() &&
               (static_cast<unsigned char>(out[out.size() - cut]) & 0xC0) == 0x80) {
            ++cut;
        }
        out.erase(out.size() - cut);
    };
    while (!out.empty() &&
           ImGui::CalcTextSize(("..." + out).c_str()).x > max_width) {
        if (keep_tail) drop_front(); else drop_back();
    }
    return "..." + out;
}

} // namespace cae::ui
