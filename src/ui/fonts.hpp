#pragma once

struct ImFont;

namespace cae::ui {

// Set by main after the atlas is built; null when the system font is absent.
extern ImFont* mono;

// DPI scale of the window, set once at startup. Theme metrics multiply by it.
extern float scale;

} // namespace cae::ui
