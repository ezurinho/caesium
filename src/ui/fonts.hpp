#pragma once

struct ImFont;

namespace cae::ui {

// Set by main after the atlas is built; null when the system font is absent.
extern ImFont* mono;

} // namespace cae::ui
