#pragma once

#include <string>
#include <string_view>

namespace cae {

struct ExecResult {
    bool ok = false;
    std::string error;
    double ms = 0.0;
};

enum class CoreMode { Sandbox, Player };

const char* mode_name(CoreMode mode);

} // namespace cae
