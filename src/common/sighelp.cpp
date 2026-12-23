#include "common/sighelp.hpp"

#include "common/complete.hpp"
#include "common/roblox_api.hpp"
#include "common/symbols.hpp"

namespace cae::sighelp {

namespace {

std::string trim(std::string s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> split_params(const std::string& text) {
    std::vector<std::string> out;
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i <= text.size(); ++i) {
        const char c = i < text.size() ? text[i] : ',';
        if (c == '(' || c == '{' || c == '[' || c == '<') {
            ++depth;
        } else if (c == ')' || c == '}' || c == ']' || c == '>') {
            if (depth > 0) --depth;
        } else if (c == ',' && depth == 0) {
            const std::string piece = trim(text.substr(start, i - start));
            if (!piece.empty()) out.push_back(piece);
            start = i + 1;
        }
    }
    return out;
}

struct Builtin {
    const char* name;
    const char* params;
    const char* returns;
};

constexpr Builtin kBuiltins[] = {
    // Globals
    {"print", "...", ""},
    {"warn", "...", ""},
    {"tostring", "value", "string"},
    {"tonumber", "value, base?", "number?"},
    {"type", "value", "string"},
    {"typeof", "value", "string"},
    {"pairs", "t", "function, table, nil"},
    {"ipairs", "t", "function, table, nil"},
    {"next", "t, index?", "any, any"},
    {"select", "index, ...", ""},
    {"pcall", "f, ...", "boolean, ..."},
    {"xpcall", "f, handler, ...", "boolean, ..."},
    {"error", "message, level?", ""},
    {"assert", "value, message?", "any"},
    {"require", "module", "any"},
    {"rawget", "t, index", "any"},
    {"rawset", "t, index, value", "table"},
    {"rawequal", "a, b", "boolean"},
    {"rawlen", "v", "number"},
    {"setmetatable", "t, meta", "table"},
    {"getmetatable", "t", "table?"},
    {"unpack", "t, i?, j?", "..."},
    {"newproxy", "addmeta?", "userdata"},
    {"loadstring", "source, chunkname?", "function?"},
    {"getfenv", "level?", "table"},
    {"setfenv", "f, env", "any"},
    {"tick", "", "number"},
    {"time", "", "number"},
    {"wait", "seconds?", "number, number"},
    {"spawn", "f", ""},
    {"delay", "seconds, f", ""},
    {"elapsedTime", "", "number"},
    {"settings", "", "GlobalSettings"},
    {"stats", "", "Stats"},
    {"version", "", "string"},
    {"ypcall", "f, ...", "boolean, ..."},
    {"printidentity", "prefix?", ""},
    {"DebuggerManager", "", "DebuggerManager"},
    // Constructors
    {"Instance.new", "className, parent?", "Instance"},
    {"Vector3.new", "x?, y?, z?", "Vector3"},
    {"Vector2.new", "x?, y?", "Vector2"},
    {"Color3.new", "r?, g?, b?", "Color3"},
    {"Color3.fromRGB", "r, g, b", "Color3"},
    {"Color3.fromHSV", "h, s, v", "Color3"},
    {"Color3.fromHex", "hex", "Color3"},
    {"CFrame.new", "...", "CFrame"},
    {"UDim.new", "scale, offset", "UDim"},
    {"UDim2.new", "xScale, xOffset, yScale, yOffset", "UDim2"},
    {"TweenInfo.new", "time?, easingStyle?, easingDirection?, repeatCount?, reverses?, delayTime?",
     "TweenInfo"},
    {"NumberRange.new", "min, max?", "NumberRange"},
    {"NumberSequence.new", "...", "NumberSequence"},
    {"ColorSequence.new", "...", "ColorSequence"},
    {"Ray.new", "origin, direction", "Ray"},
    {"Region3.new", "min, max", "Region3"},
    {"Rect.new", "minX, minY, maxX, maxY", "Rect"},
    {"Random.new", "seed?", "Random"},
    {"BrickColor.new", "...", "BrickColor"},
    {"Font.new", "family, weight?, style?", "Font"},
    {"DateTime.now", "", "DateTime"},
    {"DateTime.fromUnixTimestamp", "seconds", "DateTime"},
    {"DateTime.fromUnixTimestampMillis", "milliseconds", "DateTime"},
    {"DateTime.fromIsoDate", "isoDate", "DateTime"},
    // task
    {"task.wait", "t?", "number"},
    {"task.spawn", "f, ...", "any"},
    {"task.defer", "f, ...", "any"},
    {"task.delay", "t, f, ...", "any"},
    {"task.cancel", "thread", ""},
    {"task.synchronize", "", ""},
    {"task.desynchronize", "", ""},
    // string
    {"string.format", "format, ...", "string"},
    {"string.sub", "s, i, j?", "string"},
    {"string.find", "s, pattern, init?, plain?", "number?, number?, ..."},
    {"string.match", "s, pattern, init?", "..."},
    {"string.gmatch", "s, pattern", "function"},
    {"string.gsub", "s, pattern, repl, n?", "string, number"},
    {"string.split", "s, sep?", "{ string }"},
    {"string.len", "s", "number"},
    {"string.lower", "s", "string"},
    {"string.upper", "s", "string"},
    {"string.rep", "s, n, sep?", "string"},
    {"string.reverse", "s", "string"},
    {"string.byte", "s, i?, j?", "..."},
    {"string.char", "...", "string"},
    // table
    {"table.insert", "t, value", ""},
    {"table.remove", "t, pos?", "any"},
    {"table.concat", "t, sep?, i?, j?", "string"},
    {"table.find", "t, value, init?", "number?"},
    {"table.sort", "t, comp?", ""},
    {"table.clear", "t", ""},
    {"table.clone", "t", "table"},
    {"table.freeze", "t", "table"},
    {"table.isfrozen", "t", "boolean"},
    {"table.pack", "...", "table"},
    {"table.unpack", "t, i?, j?", "..."},
    // math
    {"math.abs", "x", "number"},
    {"math.ceil", "x", "number"},
    {"math.floor", "x", "number"},
    {"math.round", "x", "number"},
    {"math.clamp", "x, min, max", "number"},
    {"math.min", "...", "number"},
    {"math.max", "...", "number"},
    {"math.sqrt", "x", "number"},
    {"math.random", "m?, n?", "number"},
    {"math.sin", "x", "number"},
    {"math.cos", "x", "number"},
    {"math.tan", "x", "number"},
    {"math.atan2", "y, x", "number"},
    {"math.deg", "x", "number"},
    {"math.rad", "x", "number"},
    {"math.sign", "x", "number"},
    {"math.log", "x, base?", "number"},
    {"math.exp", "x", "number"},
    {"math.fmod", "x, y", "number"},
    {"math.modf", "x", "number, number"},
    {"math.noise", "x, y?, z?", "number"},
    // os
    {"os.clock", "", "number"},
    {"os.time", "table?", "number"},
    {"os.date", "format?, time?", "string, table"},
    {"os.difftime", "t2, t1", "number"},
    // coroutine
    {"coroutine.create", "f", "thread"},
    {"coroutine.resume", "co, ...", "boolean, ..."},
    {"coroutine.yield", "...", "..."},
    {"coroutine.status", "co", "string"},
    {"coroutine.wrap", "f", "function"},
    {"coroutine.isyieldable", "", "boolean"},
    {"coroutine.running", "", "thread, boolean"},
    // utf8
    {"utf8.len", "s, i?, j?", "number?"},
    {"utf8.char", "...", "string"},
    {"utf8.codepoint", "s, i?, j?", "..."},
    {"utf8.offset", "s, n, i?", "number"},
    {"utf8.codes", "s", "function"},
    // debug
    {"debug.traceback", "message?, level?", "string"},
    {"debug.info", "level, options", "..."},
    {"debug.profilebegin", "label", ""},
    {"debug.profileend", "", ""},
    // buffer
    {"buffer.create", "size", "buffer"},
    {"buffer.fromstring", "s", "buffer"},
    {"buffer.tostring", "b", "string"},
    {"buffer.len", "b", "number"},
    {"buffer.readi32", "b, offset", "number"},
    {"buffer.writei32", "b, offset, value", ""},
    {"buffer.readu8", "b, offset", "number"},
    {"buffer.writeu8", "b, offset, value", ""},
    {"buffer.readf32", "b, offset", "number"},
    {"buffer.writef32", "b, offset, value", ""},
    {"buffer.copy", "b, target, targetOffset?, sourceOffset?, count?", ""},
    {"buffer.fill", "b, offset, value, count?", ""},
};

Result from_builtin(const Builtin& b, const std::string& name) {
    Result out;
    out.ok = true;
    out.name = name;
    out.params = split_params(b.params);
    out.returns = b.returns;
    return out;
}

Result lookup_builtin(const std::string& callee, const std::string& receiver) {
    const std::string key = receiver.empty() ? callee : receiver + "." + callee;
    for (const Builtin& b : kBuiltins) {
        if (key == b.name) return from_builtin(b, key);
    }
    return {};
}

// Parses "(a, b?) -> Return" from the API dump detail.
bool parse_detail(const std::string& detail, std::vector<std::string>* params, std::string* returns) {
    if (detail.empty() || detail[0] != '(') return false;
    int depth = 0;
    size_t close = std::string::npos;
    for (size_t i = 0; i < detail.size(); ++i) {
        if (detail[i] == '(') {
            ++depth;
        } else if (detail[i] == ')') {
            --depth;
            if (depth == 0) {
                close = i;
                break;
            }
        }
    }
    if (close == std::string::npos) return false;
    *params = split_params(detail.substr(1, close - 1));
    returns->clear();
    const std::string rest = trim(detail.substr(close + 1));
    if (rest.rfind("->", 0) == 0) *returns = trim(rest.substr(2));
    return true;
}

Result lookup_api(const std::string& document, const std::string& callee, const std::string& receiver) {
    Result out;
    if (receiver.empty()) return out;
    const std::string display = receiver + "." + callee;
    if (receiver == "Instance" && callee == "new") {
        out.ok = true;
        out.name = display;
        out.params = {"className: string", "parent: Instance?"};
        out.returns = "Instance";
        return out;
    }
    std::string cls;
    if (receiver == "game") {
        cls = "DataModel";
    } else if (receiver == "workspace") {
        cls = "Workspace";
    } else if (receiver == "script") {
        cls = "Instance";
    } else {
        const auto hints = complete::type_hints(document);
        auto it = hints.find(receiver);
        if (it != hints.end()) cls = it->second;
    }
    if (cls.empty()) {
        if (callee == "IsA") {
            out.ok = true;
            out.name = display;
            out.params = {"className: string"};
            out.returns = "boolean";
        }
        return out;
    }
    for (const roblox_api::Member& m : roblox_api::members_of(cls)) {
        if (m.name != callee || m.kind != 'F') continue;
        std::vector<std::string> params;
        std::string returns;
        if (!parse_detail(m.detail, &params, &returns)) continue;
        out.ok = true;
        out.name = display;
        out.params = std::move(params);
        out.returns = std::move(returns);
        return out;
    }
    if (callee == "IsA") {
        out.ok = true;
        out.name = display;
        out.params = {"className: string"};
        out.returns = "boolean";
    }
    return out;
}

Result lookup_document(const std::string& document, const std::string& callee,
                       const std::string& receiver) {
    Result out;
    const std::vector<symbols::Token> tokens = symbols::tokenize(document);
    const int n = static_cast<int>(tokens.size());
    for (int i = 0; i < n; ++i) {
        if (tokens[i].text != "function" || tokens[i].member) continue;
        int j = i + 1;
        if (j >= n || !tokens[j].ident) continue;
        std::vector<std::string> parts;
        std::vector<std::string> seps;
        parts.push_back(tokens[j].text);
        ++j;
        while (j + 1 < n && (tokens[j].text == "." || tokens[j].text == ":") && tokens[j + 1].ident) {
            seps.push_back(tokens[j].text);
            parts.push_back(tokens[j + 1].text);
            j += 2;
        }
        if (j >= n || tokens[j].text != "(") continue;
        bool match = false;
        std::string display;
        if (receiver.empty()) {
            if (parts.size() == 1 && parts[0] == callee) {
                match = true;
                display = callee;
            }
        } else if (parts.size() >= 2) {
            const size_t k = parts.size();
            std::string full;
            for (size_t p = 0; p + 1 < k; ++p) {
                if (p > 0) full += seps[p - 1];
                full += parts[p];
            }
            if (full == receiver && parts[k - 1] == callee) {
                match = true;
                display = receiver + seps[k - 2] + callee;
            }
        }
        if (!match) continue;
        int depth = 0;
        int close = -1;
        for (int k = j; k < n; ++k) {
            if (tokens[k].text == "(") {
                ++depth;
            } else if (tokens[k].text == ")") {
                --depth;
                if (depth == 0) {
                    close = k;
                    break;
                }
            }
        }
        if (close < 0) continue;
        out.ok = true;
        out.name = display;
        out.params.clear();
        if (close > j + 1) {
            const size_t a = tokens[j + 1].start;
            const size_t b = tokens[close - 1].end;
            if (b > a && b <= document.size()) {
                out.params = split_params(document.substr(a, b - a));
            }
        }
        out.returns.clear();
        if (close + 1 < n && tokens[close + 1].text == ":") {
            std::string ret;
            const int line = tokens[close + 1].line;
            for (int k = close + 2; k < n && tokens[k].line == line; ++k) {
                const std::string& s = tokens[k].text;
                if (s == "end" || s == "local" || s == "return" || s == "if" || s == "for" ||
                    s == "while" || s == "function" || s == "then" || s == "do") {
                    break;
                }
                ret += s;
            }
            out.returns = ret;
        }
        return out;
    }
    return out;
}

} // namespace

std::string Result::label() const {
    std::string out = name;
    out += "(";
    for (size_t i = 0; i < params.size(); ++i) {
        if (i > 0) out += ", ";
        out += params[i];
    }
    out += ")";
    if (!returns.empty()) out += ": " + returns;
    return out;
}

Result lookup(const std::string& document, const std::string& callee, const std::string& receiver) {
    Result out;
    if (callee.empty()) return out;
    out = lookup_document(document, callee, receiver);
    if (out.ok) return out;
    out = lookup_api(document, callee, receiver);
    if (out.ok) return out;
    return lookup_builtin(callee, receiver);
}

Result signature_at(const std::string& text, size_t cursor) {
    Result out;
    if (cursor > text.size()) cursor = text.size();
    const std::vector<symbols::Token> tokens = symbols::tokenize(text);
    const int n = static_cast<int>(tokens.size());
    int last_before = -1;
    for (int i = 0; i < n; ++i) {
        if (tokens[i].start < cursor) {
            last_before = i;
        } else {
            break;
        }
    }
    if (last_before < 0) return out;
    int depth = 0;
    int open = -1;
    for (int i = last_before; i >= 0; --i) {
        const std::string& s = tokens[i].text;
        if (s == ")" || s == "]" || s == "}") {
            ++depth;
        } else if (s == "(" || s == "[" || s == "{") {
            if (depth > 0) {
                --depth;
                continue;
            }
            if (s == "(") open = i;
            break;
        }
        if (depth == 0 && (s == "=" || s == "then" || s == "do" || s == ";" || s == "return" ||
                           s == "else" || s == "elseif" || s == "until" || s == "local" ||
                           s == "and" || s == "or" || s == "not")) {
            break;
        }
    }
    if (open <= 0) return out;
    const symbols::Token& callee_tok = tokens[open - 1];
    if (!callee_tok.ident) return out;
    std::string receiver;
    std::string sep;
    int k = open - 2;
    if (k >= 1 && (tokens[k].text == "." || tokens[k].text == ":") && tokens[k - 1].ident) {
        sep = tokens[k].text;
        receiver = tokens[k - 1].text;
        int m = k - 2;
        while (m >= 1 && (tokens[m].text == "." || tokens[m].text == ":") && tokens[m - 1].ident) {
            receiver = tokens[m - 1].text + tokens[m].text + receiver;
            m -= 2;
        }
    }
    int active = 0;
    int nest = 0;
    for (int i = open + 1; i <= last_before; ++i) {
        const std::string& s = tokens[i].text;
        if (s == "(" || s == "[" || s == "{") {
            ++nest;
        } else if (s == ")" || s == "]" || s == "}") {
            if (nest > 0) --nest;
        } else if (nest == 0 && s == ",") {
            ++active;
        }
    }
    out = lookup(text, callee_tok.text, receiver);
    if (!out.ok) return out;
    out.name = receiver.empty() ? callee_tok.text : receiver + sep + callee_tok.text;
    out.active = active;
    out.line = tokens[open].line;
    out.column = tokens[open].column;
    return out;
}

} // namespace cae::sighelp
