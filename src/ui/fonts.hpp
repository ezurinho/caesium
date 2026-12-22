#pragma once

struct ImFont;

namespace cae::ui {

// Set by main after the atlas is built; null when the system font is absent.
extern ImFont* mono;
// Segoe UI Bold for headings and primary labels.
extern ImFont* bold;
// Bahnschrift for modal titles, the wordmark and the welcome panel.
extern ImFont* display;

// DPI scale of the window, set once at startup. Theme metrics multiply by it.
extern float scale;

} // namespace cae::ui
