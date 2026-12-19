#include "common/sunc.hpp"

#include <algorithm>

namespace cae::sunc {

const std::vector<std::string>& names() {
    // Source: https://docs.sunc.io (Closures, Debug, Drawing, Encoding, Environment,
    // Filtergc, Filesystem, Http, Instances, Metatable, Miscellaneous, Reflection,
    // Scripts, Signals, WebSocket) — 81 names.
    static const std::vector<std::string> kNames = {
        // Closures
        "checkcaller", "clonefunction", "getfunctionhash", "hookfunction", "hookmetamethod",
        "iscclosure", "isexecutorclosure", "islclosure", "loadstring", "newcclosure",
        "restorefunction",
        // Debug
        "debug.getconstant", "debug.getconstants", "debug.getproto", "debug.getprotos",
        "debug.getstack", "debug.getupvalue", "debug.getupvalues", "debug.setconstant",
        "debug.setstack", "debug.setupvalue",
        // Drawing
        "cleardrawcache", "getrenderproperty", "isrenderobj", "setrenderproperty",
        // Encoding
        "base64decode", "base64encode", "lz4compress", "lz4decompress",
        // Environment
        "getgc", "getgenv", "getreg", "getrenv",
        // Filtergc
        "filtergc",
        // Filesystem
        "appendfile", "delfile", "delfolder", "getcustomasset", "isfile", "isfolder", "listfiles",
        "loadfile", "makefolder", "readfile", "writefile",
        // Http
        "game:HttpGet",
        // Instances
        "cloneref", "compareinstances", "fireclickdetector", "fireproximityprompt",
        "firetouchinterest", "getcallbackvalue", "gethui", "getinstances", "getnilinstances",
        // Metatable
        "getnamecallmethod", "getrawmetatable", "isreadonly", "setrawmetatable", "setreadonly",
        // Miscellaneous
        "identifyexecutor", "request",
        // Reflection
        "gethiddenproperty", "getthreadidentity", "isscriptable", "sethiddenproperty",
        "setscriptable", "setthreadidentity",
        // Scripts
        "getcallingscript", "getloadedmodules", "getrunningscripts", "getscriptbytecode",
        "getscriptclosure", "getscriptfromthread", "getscripthash", "getscripts", "getsenv",
        // Signals
        "firesignal", "getconnections", "replicatesignal",
        // WebSocket
        "WebSocket",
    };
    return kNames;
}

Coverage coverage(const std::vector<std::string>& available) {
    Coverage out;
    const auto& all = names();
    out.total = static_cast<int>(all.size());
    for (const auto& name : all) {
        if (std::find(available.begin(), available.end(), name) != available.end()) {
            ++out.present;
        } else {
            out.missing.push_back(name);
        }
    }
    return out;
}

std::string line(const Coverage& coverage) {
    return "sUNC: " + std::to_string(coverage.present) + " of " + std::to_string(coverage.total) +
           " documented names present \xc2\xb7 official test must run in Roblox (r.sunc.io); not run "
           "here";
}

} // namespace cae::sunc
