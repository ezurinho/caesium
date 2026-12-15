#include "ui/app.hpp"
#include "ui/fonts.hpp"

#include <d3d11.h>
#include <dwmapi.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message,
                                                             WPARAM wparam, LPARAM lparam);

namespace {

ImFont* g_mono = nullptr;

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
float scale = 1.0f;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_CLASSDC;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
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
    if (GetFileAttributesW((fonts + L"CascadiaMono.ttf").c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::string path = utf8_path(fonts + L"CascadiaMono.ttf");
        g_mono = io.Fonts->AddFontFromFileTTF(path.c_str(), 16.0f * scale);
    }
    if (io.Fonts->Fonts.empty()) io.Fonts->AddFontDefault();
    cae::ui::mono = g_mono;
    cae::ui::scale = scale;

    // A light title bar over a dark workspace looks like two products. The
    // attribute is best-effort: older Windows builds reject it and fall back.
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));

    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(g_device, g_context);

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
