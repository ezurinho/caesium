#include "ui/app.hpp"
#include "ui/fonts.hpp"
#include "inject/inject.hpp"
#include "agent.hpp"

#include <d3d11.h>
#include <dwmapi.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <wincodec.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message,
                                                             WPARAM wparam, LPARAM lparam);

namespace {

ImFont* g_mono = nullptr;
ImFont* g_bold = nullptr;
ImFont* g_display = nullptr;

std::string utf8_path(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap = nullptr;
ID3D11RenderTargetView* g_target = nullptr;

void create_target() {
    ID3D11Texture2D* back_buffer = nullptr;
    if (SUCCEEDED(g_swap->GetBuffer(0, IID_PPV_ARGS(&back_buffer))) && back_buffer) {
        g_device->CreateRenderTargetView(back_buffer, nullptr, &g_target);
        back_buffer->Release();
    }
}

void destroy_target() {
    if (g_target) {
        g_target->Release();
        g_target = nullptr;
    }
}

bool create_device(HWND window) {
    DXGI_SWAP_CHAIN_DESC description{};
    description.BufferCount = 2;
    description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.BufferDesc.RefreshRate.Numerator = 60;
    description.BufferDesc.RefreshRate.Denominator = 1;
    description.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.OutputWindow = window;
    description.SampleDesc.Count = 1;
    description.Windowed = TRUE;
    description.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL created{};
    const HRESULT result = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &description,
        &g_swap, &g_device, &created, &g_context);
    if (FAILED(result)) return false;
    create_target();
    return g_target != nullptr;
}

void destroy_device() {
    destroy_target();
    if (g_swap) {
        g_swap->Release();
        g_swap = nullptr;
    }
    if (g_context) {
        g_context->Release();
        g_context = nullptr;
    }
    if (g_device) {
        g_device->Release();
        g_device = nullptr;
    }
}


cae::ui::App* g_app = nullptr;

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message != WM_DROPFILES && ImGui_ImplWin32_WndProcHandler(window, message, wparam, lparam)) return true;
    switch (message) {
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(wparam);
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
        for (UINT i = 0; i < count && i < 16; ++i) {
            const UINT length = DragQueryFileW(drop, i, nullptr, 0);
            if (length == 0 || length > 1024) continue;
            std::wstring path(length + 1, L'\0');
            const UINT written = DragQueryFileW(drop, i, path.data(), length + 1);
            path.resize(written);
            if (g_app) g_app->queue_drop(std::move(path));
        }
        DragFinish(drop);
        SetForegroundWindow(window);
        return 0;
    }
    case WM_SIZE:
        if (g_device && wparam != SIZE_MINIMIZED) {
            destroy_target();
            g_swap->ResizeBuffers(0, LOWORD(lparam), HIWORD(lparam), DXGI_FORMAT_UNKNOWN, 0);
            create_target();
        }
        return 0;
    case WM_KEYDOWN:
        if (wparam == VK_INSERT) {
            ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_MINIMIZE);
            return 0;
        }
        break;
    case WM_SYSCOMMAND:
        if ((wparam & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_CLOSE:
        // Close safeguard: unsaved edits raise the confirm strip instead of
        // dying; within the five-minute grace (or clean buffers) it closes.
        if (g_app && g_app->should_confirm_close()) {
            g_app->show_close_confirm();
            return 0;
        }
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

} // namespace

namespace cae::ui {
ImFont* mono = nullptr;
ImFont* bold = nullptr;
ImFont* display = nullptr;
float scale = 1.0f;
}

namespace {

// Creates the ImGui context with the same fonts and backends as the window.
bool setup_imgui(HWND window) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;

    float scale = 1.0f;
    if (const HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        const auto get_dpi =
            reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow"));
        if (get_dpi) scale = static_cast<float>(get_dpi(window)) / 96.0f;
    }

    wchar_t windows_dir[MAX_PATH] = {};
    GetWindowsDirectoryW(windows_dir, MAX_PATH);
    const std::wstring fonts = std::wstring(windows_dir) + L"\\Fonts\\";
    if (GetFileAttributesW((fonts + L"segoeui.ttf").c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::string path = utf8_path(fonts + L"segoeui.ttf");
        io.Fonts->AddFontFromFileTTF(path.c_str(), 17.0f * scale);
    }
    if (GetFileAttributesW((fonts + L"segoeuib.ttf").c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::string path = utf8_path(fonts + L"segoeuib.ttf");
        g_bold = io.Fonts->AddFontFromFileTTF(path.c_str(), 17.0f * scale);
    }
    // Bahnschrift gives headings a technical, DIN-like voice; fall back to
    // Segoe UI Bold when the variable font is missing.
    if (GetFileAttributesW((fonts + L"bahnschrift.ttf").c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::string path = utf8_path(fonts + L"bahnschrift.ttf");
        g_display = io.Fonts->AddFontFromFileTTF(path.c_str(), 22.0f * scale);
    }
    if (!g_display && GetFileAttributesW((fonts + L"segoeuib.ttf").c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::string path = utf8_path(fonts + L"segoeuib.ttf");
        g_display = io.Fonts->AddFontFromFileTTF(path.c_str(), 22.0f * scale);
    }
    if (GetFileAttributesW((fonts + L"CascadiaMono.ttf").c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::string path = utf8_path(fonts + L"CascadiaMono.ttf");
        g_mono = io.Fonts->AddFontFromFileTTF(path.c_str(), 16.0f * scale);
    }
    if (io.Fonts->Fonts.empty()) io.Fonts->AddFontDefault();
    cae::ui::mono = g_mono;
    cae::ui::bold = g_bold;
    cae::ui::display = g_display;
    cae::ui::scale = scale;

    const BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    return ImGui_ImplWin32_Init(window) && ImGui_ImplDX11_Init(g_device, g_context);
}

// Writes a 32-bit RGBA pixel buffer as a PNG through WIC.
bool save_png_rgba(const std::wstring& path, UINT width, UINT height, UINT stride,
                   const BYTE* pixels) {
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory)))) {
        return false;
    }
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* bag = nullptr;
    bool ok = false;
    if (SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, &bag)) && SUCCEEDED(frame->Initialize(bag)) &&
        SUCCEEDED(frame->SetSize(width, height))) {
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppRGBA;
        if (SUCCEEDED(frame->SetPixelFormat(&format))) {
            // The PNG encoder refuses 32bppRGBA and picks BGRA instead. The
            // staging texture is R8G8B8A8, so swap red and blue for BGRA; before
            // this the renders came out with red and blue exchanged.
            std::vector<BYTE> converted;
            const BYTE* source = pixels;
            if (IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)) {
                converted.resize(static_cast<size_t>(stride) * height);
                for (UINT y = 0; y < height; ++y) {
                    const BYTE* row = pixels + static_cast<size_t>(stride) * y;
                    BYTE* out = converted.data() + static_cast<size_t>(stride) * y;
                    for (UINT x = 0; x < width; ++x) {
                        out[x * 4 + 0] = row[x * 4 + 2];
                        out[x * 4 + 1] = row[x * 4 + 1];
                        out[x * 4 + 2] = row[x * 4 + 0];
                        out[x * 4 + 3] = row[x * 4 + 3];
                    }
                }
                source = converted.data();
            }
            if (SUCCEEDED(frame->WritePixels(height, stride, stride * height,
                                             const_cast<BYTE*>(source))) &&
                SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit())) {
                ok = true;
            }
        }
    }
    if (bag) bag->Release();
    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    factory->Release();
    return ok;
}

// Renders the real workspace into PNG files without showing a window: the window
// stays hidden, the frame is drawn into the swap chain back buffer and copied
// back through a staging texture.
int render_frames(HINSTANCE instance, const std::wstring& directory) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_CLASSDC;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    window_class.hIconSm = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    window_class.hbrBackground = nullptr;
    window_class.lpszClassName = L"CaesiumRender";
    RegisterClassExW(&window_class);

    // Every size the workspace is checked at; 1024, 1280 and 390 catch cramped layouts.
    const int sizes[][2] = {{1920, 1080}, {1440, 900}, {1366, 768},
                            {1280, 720}, {1024, 768}, {390, 844}};
    int failures = 0;
    for (const auto& size : sizes) {
        HWND window = CreateWindowExW(0, window_class.lpszClassName, L"Caesium", WS_POPUP, 0, 0,
                                      size[0], size[1], nullptr, nullptr, instance, nullptr);
        if (!window) {
            ++failures;
            continue;
        }
        if (!create_device(window) || !setup_imgui(window)) {
            ++failures;
            DestroyWindow(window);
            continue;
        }
        cae::ui::App app;
        wchar_t temp_root[MAX_PATH] = {};
        if (GetTempPathW(MAX_PATH, temp_root) > 0) {
            std::wstring root = std::wstring(temp_root) + L"caesium-render";
            // Start every capture from empty state: earlier captures in this
            // run mutate tabs (replace all, duplicate line) and a leftover
            // folder from a previous run would change what the first frame shows.
            std::error_code cleanup;
            std::filesystem::remove_all(root, cleanup);
            CreateDirectoryW(root.c_str(), nullptr);
            app.set_data_root(root);
            app.set_render_mode(true);
        }
        std::string error;
        auto draw = [&](int frames) {
            for (int i = 0; i < frames; ++i) {
                ImGui_ImplDX11_NewFrame();
                ImGui_ImplWin32_NewFrame();
                ImGui::NewFrame();
                app.frame();
                ImGui::Render();
                const float clear[4] = {0.045f, 0.048f, 0.068f, 1.0f};
                g_context->OMSetRenderTargets(1, &g_target, nullptr);
                g_context->ClearRenderTargetView(g_target, clear);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            }
        };
        auto capture = [&](const wchar_t* suffix) {
            ID3D11Texture2D* back = nullptr;
            if (FAILED(g_swap->GetBuffer(0, IID_PPV_ARGS(&back))) || !back) return false;
            bool ok = false;
            D3D11_TEXTURE2D_DESC description{};
            back->GetDesc(&description);
            description.Usage = D3D11_USAGE_STAGING;
            description.BindFlags = 0;
            description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            description.MiscFlags = 0;
            description.ArraySize = 1;
            description.MipLevels = 1;
            description.SampleDesc.Count = 1;
            description.SampleDesc.Quality = 0;
            ID3D11Texture2D* staging = nullptr;
            if (SUCCEEDED(g_device->CreateTexture2D(&description, nullptr, &staging)) && staging) {
                g_context->CopyResource(staging, back);
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (SUCCEEDED(g_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
                    wchar_t name[64] = {};
                    swprintf_s(name, L"\\caesium-%dx%d%s.png", size[0], size[1], suffix);
                    ok = save_png_rgba(directory + name, description.Width, description.Height,
                                       mapped.RowPitch, static_cast<const BYTE*>(mapped.pData));
                    g_context->Unmap(staging, 0);
                }
                staging->Release();
            }
            back->Release();
            return ok;
        };
        if (!app.initialize(window, error)) {
            ++failures;
        } else {
            g_app = &app;
            // First the default dark workspace, then the advanced layout, then
            // the animated rgb accent.
            draw(4);
            if (!capture(L"")) ++failures;
            app.preview_mode(false);
            draw(3);
            if (!capture(L"-advanced")) ++failures;
            app.preview_mode(true);
            app.preview_theme("rgb");
            draw(3);
            if (!capture(L"-rgb")) ++failures;
            // Same theme, half a period later: the hue must have moved.
            SetEnvironmentVariableW(L"CAESIUM_RGB_AT_MS", L"4500");
            draw(2);
            if (!capture(L"-rgb2")) ++failures;
            SetEnvironmentVariableW(L"CAESIUM_RGB_AT_MS", nullptr);
            app.preview_theme("carbon");
            // Workspace rail search (0.87.0): a query narrows the list, the
            // header reads shown/total and the field shows its clear button;
            // a query with no match names itself in the empty line.
            app.preview_script_filter("farm");
            draw(3);
            if (!capture(L"-scriptfilter")) ++failures;
            app.preview_script_filter("zzz");
            draw(3);
            if (!capture(L"-scriptfilter-none")) ++failures;
            app.preview_script_filter_clear();
            // And the Ctrl+Space completion popup, opened the same way the key does.
            app.preview_completion();
            draw(3);
            if (!capture(L"-complete")) ++failures;
            app.preview_replace();
            draw(3);
            if (!capture(L"-replace")) ++failures;
            // Runs the real replace-all path over the demo script, then shows the bar.
            app.preview_replace_all();
            draw(3);
            if (!capture(L"-replaced")) ++failures;
            app.preview_replace();
            draw(2);
            app.preview_goto();
            draw(3);
            if (!capture(L"-goto")) ++failures;
            // Palette filtered to recent files: the rows come from settings.json.
            app.preview_recent_palette();
            draw(3);
            if (!capture(L"-palette")) ++failures;
            // Ctrl+K command palette: every command, theme and open tab in one
            // centered overlay.
            app.preview_command_palette();
            draw(3);
            if (!capture(L"-commands")) ++failures;
            // Ctrl+K with a recents section: the last executed commands on
            // top under the muted header, newest first.
            app.preview_command_recent();
            draw(3);
            if (!capture(L"-cmdrecent")) ++failures;
            app.preview_save_output();
            draw(3);
            if (!capture(L"-saved")) ++failures;
            // Real editor operations: duplicate the cursor line, then comment a 3-line selection.
            app.preview_duplicate_line();
            draw(3);
            if (!capture(L"-duplicate")) ++failures;
            app.preview_comment_toggle();
            draw(3);
            if (!capture(L"-comment")) ++failures;
            // Find across every open tab, opened the same way Ctrl+Shift+F does.
            app.preview_search();
            draw(3);
            if (!capture(L"-search")) ++failures;
            // Workspace presets dialog: save/apply/delete named snapshots.
            app.preview_presets();
            draw(3);
            if (!capture(L"-presets")) ++failures;
            // Run queue progress in the status bar after the first job completes.
            app.preview_queue();
            draw(3);
            if (!capture(L"-queue")) ++failures;
            // Bookmarked lines tinted in the editor and counted in the status bar.
            app.preview_bookmarks();
            draw(3);
            if (!capture(L"-bookmarks")) ++failures;
            // The function outline: Ctrl+Shift+O opens the palette on the fn rows.
            app.preview_outline();
            draw(3);
            if (!capture(L"-outline")) ++failures;
            // Line tools: dedupe repeated lines, then sort shortest to longest.
            app.preview_line_tools();
            draw(3);
            if (!capture(L"-linetools")) ++failures;
            // Edit history: conversions with size before/after, time and repeat.
            if (!app.preview_history()) ++failures;
            draw(3);
            if (!capture(L"-history")) ++failures;
            // Case conversion tools: uppercase applied to a two-line selection.
            app.preview_caseops();
            draw(3);
            if (!capture(L"-case")) ++failures;
            // Document statistics: lines, words, chars, bytes and longest line.
            app.preview_stats();
            draw(3);
            if (!capture(L"-stats")) ++failures;
            // Color swatches: Color3 literals of the active tab with hex and line.
            app.preview_colors();
            draw(3);
            if (!capture(L"-colors")) ++failures;
            // Breadcrumbs: the block chain above the cursor, clickable to jump.
            app.preview_crumbs();
            draw(3);
            if (!capture(L"-crumbs")) ++failures;
            // Encoding and BOM modal: detected encoding, BOM, endings and actions.
            app.preview_encoding();
            draw(3);
            if (!capture(L"-encoding")) ++failures;
            // Replace preview: matches, affected lines and before/after rows.
            app.preview_replace_preview();
            draw(3);
            if (!capture(L"-replacepreview")) ++failures;
            // Run queue history: finished jobs with duration and retry.
            app.preview_queue_history();
            draw(3);
            if (!capture(L"-qhistory")) ++failures;
            // Luau format preview: before/after rows, indent toggle and format on save.
            app.preview_format();
            draw(3);
            if (!capture(L"-format")) ++failures;
            // Environment panel: probed executor names with the honest sUNC line.
            app.preview_environment();
            draw(3);
            if (!capture(L"-environment")) ++failures;
            // Live diagnostics panel: pid, uptime, mode, version, init state,
            // pipe rows with the muted last-refresh line and refresh button.
            app.preview_diagnostics();
            draw(3);
            if (!capture(L"-diagnostics")) ++failures;
            // Activity log: timestamped event rows, the filter box, copy and
            // clear. Session-only ring of the last ~200 user-relevant events.
            app.preview_action_log();
            draw(3);
            if (!capture(L"-actionlog")) ++failures;
            // Script hub: client-side filter, source buttons and saved-list exchange.
            app.preview_hub();
            draw(3);
            if (!capture(L"-hub")) ++failures;
            // Hub game filter (0.76.0): the dropdown narrowed to one game.
            app.preview_hub_game_filter();
            draw(3);
            if (!capture(L"-gamefilter")) ++failures;
            // Instance explorer: services and children of the live game.
            app.preview_explorer();
            draw(3);
            if (!capture(L"-explorer")) ++failures;
            // Instance explorer with a filter typed: the match count in the
            // subtitle and only the matching rows in the list.
            app.preview_explorer_filter();
            draw(3);
            if (!capture(L"-explorer-filter")) ++failures;
            // Problems view (0.112.0): live lint on the open tab plus errors
            // from the output, the severity chips, search and the fix button.
            app.preview_problems();
            draw(3);
            if (!capture(L"-problems")) ++failures;
            // The same view on the errors-only chip.
            app.preview_problems_errors();
            draw(3);
            if (!capture(L"-problems-errors")) ++failures;
            // Editor underlines (0.113.0): live lint marks under the code and
            // the problems count in the status bar.
            app.preview_underlines();
            draw(3);
            if (!capture(L"-underlines")) ++failures;
            // More Luau lints (0.115.0): shadow, duplicate condition, and/or,
            // for range, unbalanced assignment and comparison precedence rows.
            app.preview_lints();
            draw(3);
            if (!capture(L"-lints")) ++failures;
            // Hover info (0.116.0): the tooltip over a documented function,
            // with the doc comment above its declaration.
            app.preview_hover();
            draw(3);
            if (!capture(L"-hover")) ++failures;
            // API hover (0.127.0): the tooltip over a Roblox API member with
            // its type and read-only note, over the new API lint underlines.
            app.preview_api_hover();
            draw(3);
            if (!capture(L"-apihover")) ++failures;
            // Full sticky scroll (0.116.0): the enclosing block headers
            // stacked at the top of the editor while the cursor is deep inside.
            app.preview_sticky();
            draw(3);
            if (!capture(L"-sticky")) ++failures;
            // Toast corner: a success, an info and an error stacked bottom-right.
            app.preview_toasts();
            draw(1);
            if (!capture(L"-toasts")) ++failures;
            // Click-to-copy: the top toast freshly clicked, its "copied"
            // tick still alive next to the text.
            app.preview_toast_copy();
            // Two frames: AlwaysAutoResize grows the toast around the
            // "copied" tick on the frame after it first appears.
            draw(2);
            if (!capture(L"-toastcopy")) ++failures;
            // Toast dismissal (0.77.0): the stack with one toast already
            // dismissed via the × — two left, each with its close button.
            app.preview_toast_dismiss();
            draw(1);
            if (!capture(L"-toastdismiss")) ++failures;
            // Word-count popover (0.77.0): the status segment clicked, the
            // character/line detail counts open above the bar.
            app.preview_wc_popover();
            draw(3);
            if (!capture(L"-wcpop")) ++failures;
            // Zoom badge (0.78.0): the status bar chip at 125 %, freshly
            // inside its two-second hold after the ladder stepped up.
            app.preview_zoom_badge();
            draw(3);
            if (!capture(L"-zoombadge")) ++failures;
            app.preview_zoom_badge_clear();
            // Unsaved-changes dot (0.78.0): the pinned dirty tab wears the
            // dot beside its label; the dirty label so long it overflows
            // hides its own dot.
            app.preview_tab_dot();
            draw(3);
            if (!capture(L"-tabdot")) ++failures;
            app.preview_tab_dot_clear();
            // Mandatory-update gate (0.80.0): amber `update required` chip in the
            // top bar and the updates panel open with the gate reason.
            app.preview_update_gate();
            draw(3);
            if (!capture(L"-updategate")) ++failures;
            app.preview_update_gate_clear();
            // Attach handshake while the core pipe is still being retried: amber
            // strip with the live countdown and the attach toast.
            app.preview_attach_wait(12);
            draw(1);
            if (!capture(L"-attach-wait")) ++failures;
            // The 45 s timeout: red strip and error toast.
            app.preview_attach_wait(45);
            draw(1);
            if (!capture(L"-attach-timeout")) ++failures;
            // Attach preflight (0.82.0): a Fishstrap copy in a loaded place by
            // its client log; the target card and the status bar name the
            // loader, the signal and the pid.
            app.preview_preflight();
            draw(3);
            if (!capture(L"-preflight")) ++failures;
            app.preview_preflight_clear();
            // Degraded-core banner: the init error the diagnostics reported,
            // with the dismiss X pinned to the right edge.
            app.preview_degraded_banner();
            draw(3);
            if (!capture(L"-banner")) ++failures;
            // Settings modal filtered by the search field: only the opacity rows
            // (advanced mode, where the fine options live).
            app.preview_settings_search();
            draw(4);
            if (!capture(L"-settings-search")) ++failures;
            // Settings modal in advanced mode: every panel, fine setting and tool.
            app.preview_settings();
            draw(4);
            if (!capture(L"-settings-advanced")) ++failures;
            // Settings modal in simple mode: only the basic options.
            app.preview_mode(true);
            app.preview_settings();
            draw(4);
            if (!capture(L"-settings")) ++failures;
            // Shortcuts sheet: every key chord in one glass sheet (F1).
            app.preview_shortcuts();
            draw(4);
            if (!capture(L"-shortcuts")) ++failures;
            // First-run tips strip: the three chord rows shown on a fresh data dir.
            app.preview_tips();
            draw(4);
            if (!capture(L"-tips")) ++failures;
            // Focus mode while typing: sidebar tool tiles hidden, the session
            // banner dimmed, the editor front and centre.
            app.preview_focus();
            draw(3);
            if (!capture(L"-focus")) ++failures;
            // Tab pinning: two scratch tabs pinned to the front of the strip
            // (accent bar on the left edge), focus mode off again.
            app.preview_tab_pins();
            draw(3);
            if (!capture(L"-pins")) ++failures;
            // Reopen closed tab: the just-closed scratch tab back on the
            // strip, named in the success toast.
            app.preview_reopen();
            draw(3);
            if (!capture(L"-reopen")) ++failures;
            // Duplicate tab: the active tab cloned right after itself, named
            // " (copy)", with the success toast.
            app.preview_duplicate_tab();
            draw(3);
            if (!capture(L"-duptab")) ++failures;
            // Word wrap: the preference toggled on, the success toast in the
            // corner.
            app.preview_word_wrap();
            draw(3);
            if (!capture(L"-wrap")) ++failures;
            // Backup reminder strip: a dirty buffer past the threshold with
            // no autosave snapshot covering it.
            app.preview_backup_remind();
            draw(3);
            if (!capture(L"-backup")) ++failures;
            // Backup now: the status-bar button and its confirmation toast.
            app.preview_backup_now();
            draw(3);
            if (!capture(L"-backupnow")) ++failures;
            // Close safeguard: the confirm strip behind the window X while a
            // buffer is dirty.
            app.preview_close_confirm();
            draw(3);
            if (!capture(L"-close")) ++failures;
            // Tab rename in place: the active strip tab swapped for an
            // inline edit (the candidate carries trailing spaces to trim).
            app.preview_tab_rename();
            draw(3);
            if (!capture(L"-renametab")) ++failures;
            // Hub clear recents: the button next to the search and the
            // confirmation toast naming the removed count. Runs last of the
            // pair so the open hub never leaks into an earlier capture.
            app.preview_hub_clear_recent();
            draw(3);
            if (!capture(L"-clearrecent")) ++failures;
            // Minimap (0.108.0): the code preview on the right of a long
            // script, scrolled to the middle so the viewport box shows.
            app.preview_minimap();
            draw(3);
            if (!capture(L"-minimap")) ++failures;
            // Minimap off: the editor takes the full width again.
            app.preview_minimap_off();
            draw(3);
            if (!capture(L"-minimap-off")) ++failures;
            // Welcome panel: a fresh scratch tab shows the brand, a short line
            // and four quick actions instead of an empty grid.
            app.preview_welcome();
            draw(3);
            if (!capture(L"-welcome")) ++failures;
            app.preview_mode(false);
            // References (0.114.0): every use of the local under the cursor,
            // with line, column and a preview of each line.
            app.preview_references();
            draw(3);
            if (!capture(L"-references")) ++failures;
            // Rename symbol (0.114.0): the rename box with the new name typed.
            app.preview_symbol_rename();
            draw(3);
            if (!capture(L"-rename-symbol")) ++failures;
            // Replace in all tabs (0.117.0): the find-in-all-tabs modal with
            // the replace row filled and matches across two tabs.
            app.preview_replace_tabs();
            draw(3);
            if (!capture(L"-replace-tabs")) ++failures;
            // Replace preview (0.117.0): per-tab counts and before -> after
            // rows before apply all rewrites every open tab.
            app.preview_replace_tabs_preview();
            draw(3);
            if (!capture(L"-replace-tabs-preview")) ++failures;
            // Fix all (0.117.0): the Problems view with fix all and every safe
            // fix kind: unused name, unused import, wait, not and chained
            // comparison, plus a placeholder read that has no fix.
            app.preview_fixall();
            draw(3);
            if (!capture(L"-fixall")) ++failures;
            // Signature help (0.118.0): the call signature popup while the
            // cursor is inside a call, with the active parameter highlighted.
            app.preview_signature();
            draw(3);
            if (!capture(L"-sighelp")) ++failures;
            // Signature help on a Roblox API call: the API dump signature with
            // its return type.
            app.preview_signature_api();
            draw(3);
            if (!capture(L"-sighelp-api")) ++failures;
            // New lints (0.118.0): deprecated globals, unknown types, table
            // literals, uninitialized locals and the two new quick fixes.
            app.preview_lints2();
            draw(3);
            if (!capture(L"-lints2")) ++failures;
            // Inlay hints (0.119.0): inferred types after local declarations
            // that have no type annotation.
            app.preview_inlay();
            draw(3);
            if (!capture(L"-inlay")) ++failures;
            // New lints (0.119.0): unknown globals, same line statements,
            // duplicate functions, implicit returns, table operations, format
            // strings and the two new quick fixes.
            app.preview_lints3();
            draw(3);
            if (!capture(L"-lints3")) ++failures;
            // Workspace symbols (0.120.0): functions, locals and for names
            // from every open tab, filtered by a query.
            app.preview_workspace_symbols();
            draw(3);
            if (!capture(L"-wsym")) ++failures;
            // Call hierarchy (0.120.0): callers and calls of the function
            // under the cursor across the open tabs.
            app.preview_call_hierarchy();
            draw(3);
            if (!capture(L"-callhier")) ++failures;
            // Streamer mode (0.120.0): the user name and profile paths masked
            // in the output and a toast.
            app.preview_streamer();
            draw(3);
            if (!capture(L"-streamer")) ++failures;
            // Find in workspace files (0.121.0): matches across the .lua files
            // in the workspace folder on disk.
            app.preview_workspace_search();
            draw(3);
            if (!capture(L"-wsearch")) ++failures;
            // Replace in workspace files (0.121.0): the preview rows before
            // apply all rewrites the workspace files.
            app.preview_workspace_replace_preview();
            draw(3);
            if (!capture(L"-wreplace")) ++failures;
            // Matching bracket highlight (0.121.0): the bracket at the cursor
            // and its partner boxed in the accent color.
            app.preview_brackets();
            draw(3);
            if (!capture(L"-brackets")) ++failures;
            // Indent guides (0.121.0): faint lines in the leading whitespace
            // of a nested script.
            app.preview_indent_guides();
            draw(3);
            if (!capture(L"-guides")) ++failures;
            // Go to type definition (0.122.0): the modal lists the members
            // of the Roblox class with a filter box.
            app.preview_type_defs();
            draw(3);
            if (!capture(L"-typedefs")) ++failures;
            // Require links (0.122.0): every require in the tab with its
            // target file and a found or missing badge.
            app.preview_require_links();
            draw(3);
            if (!capture(L"-requirelinks")) ++failures;
            // Regex search (0.123.0): the find bar with the .* chip on and
            // three matches for a pattern.
            app.preview_regex();
            draw(3);
            if (!capture(L"-regex")) ++failures;
            // Occurrence highlight (0.123.0): every use of the symbol under
            // the cursor gets a soft accent wash.
            app.preview_occurrences();
            draw(3);
            if (!capture(L"-occurrences")) ++failures;
            // Todos (0.123.0): TODO, FIXME, NOTE and HACK comments in the
            // active tab with tag, file:line and text.
            app.preview_todos();
            draw(3);
            if (!capture(L"-todos")) ++failures;
            // Repo agent (0.128.0): the agent panel with the real one-line
            // report, the light repo checks and the learned stats; then the
            // same panel in the daylight theme to check light mode.
            app.preview_mode(false);
            app.preview_agent();
            draw(3);
            if (!capture(L"-agent")) ++failures;
            app.preview_theme("light");
            app.preview_agent();
            draw(3);
            if (!capture(L"-agentlight")) ++failures;
            app.preview_theme("carbon");
            g_app = nullptr;
            app.shutdown();
        }
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        destroy_device();
        DestroyWindow(window);
    }
    UnregisterClassW(window_class.lpszClassName, instance);
    CoUninitialize();
    std::printf("render: %d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

int probe_state() {
    using namespace cae::inject;
    const LogGameState log = read_roblox_log_state();
    const char* log_name = log == LogGameState::InGame ? "InGame"
                           : log == LogGameState::Home ? "Home" : "Unknown";
    const std::vector<Target> targets = find_roblox();
    const AttachStage stage = attach_stage(targets);
    const char* stage_name = stage == AttachStage::Ready ? "Ready"
                             : stage == AttachStage::HomeOnly ? "HomeOnly"
                             : stage == AttachStage::SecondaryOnly ? "SecondaryOnly"
                             : stage == AttachStage::AccessDenied ? "AccessDenied" : "NoProcess";
    std::printf("log=%s stage=%s game_loaded=%d targets=%zu\n", log_name, stage_name,
                game_loaded(targets) ? 1 : 0, targets.size());
    for (const Target& t : targets) {
        std::printf("pid=%u kind=%s home=%d game_window=%d in_game_log=%d window=%d title=\"%s\" boot=%s\n",
                    t.pid, t.kind == RobloxKind::Player ? "player" : t.kind == RobloxKind::Store ? "store" : "none",
                    t.home ? 1 : 0, t.game_window ? 1 : 0, t.in_game_log ? 1 : 0, t.has_window ? 1 : 0,
                    wide_to_utf8(t.window_title).c_str(), t.bootstrapper.c_str());
    }
    std::fflush(stdout);
    return 0;
}

} // namespace

// A GUI build has no console of its own. When stdout is not redirected,
// borrow the parent terminal so --agent-run and --agent-status can print.
void ensure_console_output() {
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out != nullptr && out != INVALID_HANDLE_VALUE) return;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* stream = nullptr;
        freopen_s(&stream, "CONOUT$", "w", stdout);
        freopen_s(&stream, "CONOUT$", "w", stderr);
    }
}

int run_agent_cli(const cae::agent::ActionOptions& base, bool run, bool status, bool json,
                  bool dry_run, bool reset, const std::string& root_override,
                  long long cooldown_seconds) {
    cae::agent::ActionOptions options = base;
    if (!root_override.empty()) options.repo_root = root_override;
    options.dry_run = dry_run;
    if (cooldown_seconds > 0) options.cooldown_seconds = cooldown_seconds;
    if (reset) {
        std::string detail;
        const bool ok = cae::agent::reset_memory(options, detail);
        if (json) {
            const cae::agent::StatusSummary summary = cae::agent::status(options);
            std::printf("%s\n", cae::agent::status_json(summary).c_str());
        } else {
            std::printf("agent reset: %s\n", detail.c_str());
        }
        std::fflush(stdout);
        return ok ? 0 : 1;
    }
    if (status || !run) {
        const cae::agent::StatusSummary summary = cae::agent::status(options);
        if (json) {
            std::printf("%s\n", cae::agent::status_json(summary).c_str());
        } else {
            std::printf("%s\n", summary.report_line.c_str());
            for (const auto& [kind, stat] : summary.per_kind) {
                const long rate = std::lround(
                    (stat.wins + 1.0) / (stat.wins + stat.losses + 2.0) * 100.0);
                const long confidence = std::lround(cae::agent::stat_confidence(stat) * 100.0);
                const auto learned_it = summary.learned.find(kind);
                const long learned = learned_it == summary.learned.end()
                                         ? rate
                                         : std::lround(learned_it->second * 100.0);
                std::printf("  %s: %d/%d wins, rate %ld%%, learned %ld%%, confidence %ld%%, streak %d\n",
                            kind.c_str(), stat.wins, stat.tries, rate, learned, confidence,
                            stat.streak);
            }
            for (const auto& [kind, by_context] : summary.contexts) {
                for (const auto& [context, stat] : by_context) {
                    if (stat.tries <= 0) continue;
                    const long confidence =
                        std::lround(cae::agent::stat_confidence(stat) * 100.0);
                    std::printf("    context %s / %s: %d/%d wins, confidence %ld%%\n",
                                kind.c_str(), context.c_str(), stat.wins, stat.tries, confidence);
                }
            }
            for (const auto& entry : summary.blocked) {
                std::printf("  blocked %s (%s): %d failures, retry after %s\n",
                            entry.kind.c_str(), entry.context.c_str(), entry.failures,
                            entry.retry_after.empty() ? "next cycle" : entry.retry_after.c_str());
            }
            if (summary.last_observation.ts.empty()) {
                std::printf("  cycles %d, no observation saved yet\n", summary.cycles);
            } else {
                const cae::agent::LastObservation& last = summary.last_observation;
                std::printf("  cycles %d, last observe %d/%d checks in %lld ms",
                            summary.cycles, last.passed, last.checks, last.duration_ms);
                if (!last.slowest_check.empty()) {
                    std::printf(" (slowest %s %lld ms)", last.slowest_check.c_str(),
                                last.slowest_check_ms);
                }
                std::printf(" on %s (%s) via %s\n", last.version.c_str(), last.ts.c_str(),
                            last.top.empty() ? "nothing to do" : last.top.c_str());
            }
            if (summary.last) {
                std::printf("  last: %s %s: %s\n", summary.last->ts.c_str(),
                            summary.last->kind.c_str(), summary.last->detail.c_str());
            }
        }
        std::fflush(stdout);
        return 0;
    }
    const cae::agent::CycleReport report = cae::agent::run_cycle(options);
    if (json) {
        std::printf("%s\n", cae::agent::cycle_json(report).c_str());
    } else {
        std::printf("%s\n", report.report_line.c_str());
        if (report.chosen) {
            std::printf("chosen: %s (%s) %s\n", report.chosen->kind.c_str(),
                        report.chosen->context.c_str(), report.result.ok ? "ok" : "failed");
            std::printf("detail: %s\n", report.result.detail.c_str());
        }
    }
    std::fflush(stdout);
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    std::wstring render_directory;
    bool agent_run = false;
    bool agent_status = false;
    bool agent_json = false;
    bool agent_dry_run = false;
    bool agent_reset = false;
    long long agent_cooldown = 0;
    std::string agent_root;
    // Headless state dump for support: prints every Roblox copy the injector
    // sees (pid, kind, home, game window, log state) and exits. No window.
    if (int count = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i) {
            const std::wstring arg = argv[i];
            if (arg == L"--render" && i + 1 < count) render_directory = argv[++i];
            else if (arg == L"--probe-state") {
                LocalFree(argv);
                return probe_state();
            } else if (arg == L"--agent-run") {
                agent_run = true;
            } else if (arg == L"--agent-status") {
                agent_status = true;
            } else if (arg == L"--agent-json") {
                agent_json = true;
            } else if (arg == L"--agent-dry-run") {
                agent_dry_run = true;
                if (!agent_run && !agent_status) agent_run = true;
            } else if (arg == L"--agent-reset") {
                agent_reset = true;
            } else if (arg == L"--agent-root" && i + 1 < count) {
                agent_root = utf8_path(argv[++i]);
            } else if (arg == L"--agent-cooldown" && i + 1 < count) {
                agent_cooldown = std::wcstoll(argv[++i], nullptr, 10);
            }
        }
        LocalFree(argv);
    }
    if (agent_run || agent_status || agent_reset || agent_json) {
        ensure_console_output();
        cae::agent::ActionOptions options;
        std::error_code ec;
        const std::filesystem::path cwd = std::filesystem::current_path(ec);
        if (!ec) options.start_dir = utf8_path(cwd.wstring());
        wchar_t exe_buffer[MAX_PATH * 2] = {};
        const DWORD exe_size =
            GetModuleFileNameW(nullptr, exe_buffer, static_cast<DWORD>(std::size(exe_buffer)));
        if (exe_size > 0) {
            const std::filesystem::path exe_path(std::wstring(exe_buffer, exe_size));
            options.extra_dir = utf8_path(exe_path.parent_path().wstring());
        }
        return run_agent_cli(options, agent_run, agent_status, agent_json, agent_dry_run,
                             agent_reset, agent_root, agent_cooldown);
    }
    if (!render_directory.empty()) return render_frames(instance, render_directory);

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_CLASSDC;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    // Resource id 1 from caesium.rc: the title bar, the taskbar button and
    // Alt-Tab all take this icon, and Explorer reads the same one from the exe.
    window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    window_class.hIconSm = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    window_class.hbrBackground = nullptr;
    window_class.lpszClassName = L"CaesiumWorkspace";
    RegisterClassExW(&window_class);

    const DWORD style = WS_OVERLAPPEDWINDOW;
    RECT rect{0, 0, 1360, 860};
    AdjustWindowRectEx(&rect, style, FALSE, 0);
    HWND window = CreateWindowExW(0, window_class.lpszClassName, L"Caesium", style,
                                  CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                  rect.bottom - rect.top, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;

    if (!create_device(window)) {
        destroy_device();
        UnregisterClassW(window_class.lpszClassName, instance);
        return 1;
    }

    ShowWindow(window, SW_SHOWDEFAULT);
    UpdateWindow(window);

    setup_imgui(window);

    cae::ui::App app;
    std::string error;
    if (!app.initialize(window, error)) {
        MessageBoxW(window, L"The workspace could not start.", L"Caesium", MB_ICONERROR);
    }
    g_app = &app;
    DragAcceptFiles(window, TRUE);

    bool running = true;
    while (running) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (message.message == WM_QUIT) running = false;
        }
        if (!running) break;
        if (IsIconic(window)) {
            Sleep(10);
            continue;
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        app.frame();

        ImGui::Render();
        const float clear[4] = {0.045f, 0.048f, 0.068f, 1.0f};
        g_context->OMSetRenderTargets(1, &g_target, nullptr);
        g_context->ClearRenderTargetView(g_target, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swap->Present(1, 0);

        if (app.wants_quit()) running = false;
    }

    app.shutdown();
    g_app = nullptr;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    destroy_device();
    DestroyWindow(window);
    UnregisterClassW(window_class.lpszClassName, instance);
    return 0;
}
