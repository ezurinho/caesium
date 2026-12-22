#include "common/complete.hpp"

#include "common/roblox_api.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace cae::complete {

namespace {

std::string lower(std::string value) {
    for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

bool is_word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool starts_with(const std::string& text, size_t at, const char* prefix) {
    const size_t length = std::strlen(prefix);
    return at + length <= text.size() && text.compare(at, length, prefix) == 0;
}

std::string truncate(std::string text, size_t limit) {
    if (text.size() > limit) {
        text.resize(limit - 1);
        text += "\xe2\x80\xa6";
    }
    return text;
}

bool is_zero_arg(const std::string& name) {
    static const std::unordered_set<std::string> names = {
        "time", "clock", "running", "isyieldable", "gcinfo", "tick", "Random",
        "White", "Gray", "Black", "Red", "Blue", "Green", "Yellow",
    };
    return names.find(name) != names.end();
}

std::vector<Item> fn_list(const char* owner, const std::vector<const char*>& names) {
    std::vector<Item> items;
    for (const char* raw : names) {
        const std::string name(raw);
        Item item;
        item.label = name;
        item.kind = "method";
        item.detail = std::string(owner) + "." + name + (is_zero_arg(name) ? "()" : "(...)");
        item.insert = name + (is_zero_arg(name) ? "()" : "($0)");
        items.push_back(std::move(item));
    }
    return items;
}

std::vector<Item> const_list(const char* owner, const std::vector<const char*>& names) {
    std::vector<Item> items;
    for (const char* raw : names) {
        const std::string name(raw);
        items.push_back(Item{name, "property", std::string(owner) + "." + name, name});
    }
    return items;
}

const std::map<std::string, std::vector<Item>>& members() {
    static const std::map<std::string, std::vector<Item>> table = {
        {"game:",
         {{"GetService", "member", "game:GetService(\"Players\")", "GetService(\"Players\")"},
          {"Players", "member", "local player list", "Players"},
          {"Workspace", "member", "the 3D world", "Workspace"},
          {"ReplicatedStorage", "member", "shared instances", "ReplicatedStorage"},
          {"HttpService", "member", "json and requests", "HttpService"},
          {"RunService", "member", "frame events", "RunService"},
          {"Lighting", "member", "lighting settings", "Lighting"},
          {"StarterGui", "member", "interface root", "StarterGui"}}},
        {"task.",
         {{"wait", "member", "task.wait(seconds)", "wait()"},
          {"spawn", "member", "task.spawn(fn)", "spawn()"},
          {"defer", "member", "task.defer(fn)", "defer()"},
          {"delay", "member", "task.delay(seconds, fn)", "delay()"},
          {"cancel", "member", "task.cancel(thread)", "cancel()"}}},
        {"Instance.",
         {{"new", "member", "Instance.new(className, parent)", "new(\"Part\")"}}},
        {"string.",
         {{"format", "member", "string.format(fmt, ...)", "format()"},
          {"split", "member", "string.split(text, sep)", "split()"},
          {"find", "member", "string.find(text, pattern)", "find()"},
          {"gsub", "member", "string.gsub(text, pattern, rep)", "gsub()"}}},
        {"table.",
         {{"insert", "member", "table.insert(list, value)", "insert()"},
          {"remove", "member", "table.remove(list, index)", "remove()"},
          {"concat", "member", "table.concat(list, sep)", "concat()"},
          {"find", "member", "table.find(list, value)", "find()"}}},
        {"math.",
         {{"clamp", "member", "math.clamp(value, min, max)", "clamp()"},
          {"floor", "member", "math.floor(value)", "floor()"},
          {"random", "member", "math.random(min, max)", "random()"},
          {"abs", "member", "math.abs(value)", "abs()"}}},
        {"os.",
         {{"time", "member", "os.time()", "time()"}, {"clock", "member", "os.clock()", "clock()"}}},
    };
    return table;
}

const std::map<std::string, std::vector<Item>>& library_members() {
    static const std::map<std::string, std::vector<Item>> table = {
        {"string.",
         fn_list("string", {"byte", "char", "find", "format", "gmatch", "gsub", "len", "lower",
                            "match", "rep", "reverse", "sub", "upper", "split", "pack", "packsize",
                            "unpack"})},
        {"table.",
         fn_list("table", {"insert", "remove", "concat", "find", "pack", "unpack", "move",
                           "create", "clear", "freeze", "isfrozen", "clone", "sort", "getn",
                           "maxn"})},
        {"math.",
         [&] {
             auto items = fn_list("math", {"abs", "acos", "asin", "atan", "atan2", "ceil", "clamp",
                                           "cos", "cosh", "deg", "exp", "floor", "fmod", "frexp",
                                           "ldexp", "lerp", "log", "log10", "map", "max", "min",
                                           "modf", "noise", "pow", "rad", "random", "randomseed",
                                           "round", "sign", "sin", "sinh", "sqrt", "tan", "tanh",
                                           "isnan", "isinf", "isfinite"});
             const auto constants =
                 const_list("math", {"pi", "huge", "nan", "e", "phi", "sqrt2", "tau"});
             items.insert(items.end(), constants.begin(), constants.end());
             return items;
         }()},
        {"os.", fn_list("os", {"clock", "date", "difftime", "time"})},
        {"coroutine.",
         fn_list("coroutine",
                 {"close", "create", "isyieldable", "resume", "running", "status", "wrap", "yield",
                  "finally"})},
        {"bit32.",
         fn_list("bit32", {"arshift", "band", "bnot", "bor", "byteswap", "btest", "bxor", "countlz",
                           "countrz", "extract", "lrotate", "lshift", "replace", "rrotate",
                           "rshift"})},
        {"utf8.", fn_list("utf8", {"char", "codepoint", "codes", "len", "offset"})},
        {"debug.",
         fn_list("debug", {"info", "traceback", "getinfo", "getconstants", "getconstant",
                           "setconstant", "getproto", "getprotos", "getupvalue", "getupvalues",
                           "setupvalue", "getstack", "setstack", "profilebegin", "profileend",
                           "setmemorycategory", "resetmemorycategory"})},
        {"buffer.",
         fn_list("buffer", {"create", "fromstring", "tostring", "len", "copy", "fill", "readi8",
                            "readu8", "readi16", "readu16", "readi32", "readu32", "readf32",
                            "readf64", "writei8", "writeu8", "writei16", "writeu16", "writei32",
                            "writeu32", "writef32", "writef64", "readstring", "writestring",
                            "readbits", "writebits"})},
        {"Vector3.",
         [&] {
             auto items = fn_list("Vector3", {"new", "FromNormalId", "FromAxis"});
             const auto constants = const_list("Vector3", {"zero", "one", "xAxis", "yAxis", "zAxis"});
             items.insert(items.end(), constants.begin(), constants.end());
             return items;
         }()},
        {"Vector2.",
         [&] {
             auto items = fn_list("Vector2", {"new", "FromNormalId", "FromAxis"});
             const auto constants = const_list("Vector2", {"zero", "one", "xAxis", "yAxis"});
             items.insert(items.end(), constants.begin(), constants.end());
             return items;
         }()},
        {"CFrame.",
         [&] {
             auto items = fn_list("CFrame", {"new", "fromEulerAngles", "fromEulerAnglesXYZ",
                                             "fromEulerAnglesYXZ", "Angles", "fromAxisAngle",
                                             "fromMatrix", "lookAt", "lookAlong"});
             const auto constants = const_list("CFrame", {"identity"});
             items.insert(items.end(), constants.begin(), constants.end());
             return items;
         }()},
        {"Color3.", fn_list("Color3", {"new", "fromRGB", "fromHSV", "fromHex"})},
        {"UDim.", fn_list("UDim", {"new"})},
        {"UDim2.", fn_list("UDim2", {"new", "fromScale", "fromOffset"})},
        {"BrickColor.",
         fn_list("BrickColor", {"new", "fromRGB", "fromHex", "Random", "White", "Gray", "Black",
                                "Red", "Blue", "Green", "Yellow"})},
        {"TweenInfo.", fn_list("TweenInfo", {"new"})},
        {"NumberRange.", fn_list("NumberRange", {"new"})},
        {"NumberSequence.", fn_list("NumberSequence", {"new"})},
        {"NumberSequenceKeypoint.", fn_list("NumberSequenceKeypoint", {"new"})},
        {"ColorSequence.", fn_list("ColorSequence", {"new"})},
        {"ColorSequenceKeypoint.", fn_list("ColorSequenceKeypoint", {"new"})},
        {"Ray.", fn_list("Ray", {"new"})},
        {"Region3.", fn_list("Region3", {"new"})},
        {"Rect.", fn_list("Rect", {"new"})},
        {"Random.", fn_list("Random", {"new"})},
        {"PhysicalProperties.", fn_list("PhysicalProperties", {"new"})},
        {"Font.", fn_list("Font", {"new", "fromEnum", "fromName", "fromId"})},
        {"Axes.", fn_list("Axes", {"new"})},
        {"Faces.", fn_list("Faces", {"new"})},
        {"Vector3int16.", fn_list("Vector3int16", {"new"})},
        {"Vector2int16.", fn_list("Vector2int16", {"new"})},
    };
    return table;
}

std::unordered_map<std::string, std::vector<Item>>& item_cache() {
    static std::unordered_map<std::string, std::vector<Item>> cache;
    return cache;
}

const std::vector<Item>& cached(const std::string& key, std::vector<Item> items) {
    auto& cache = item_cache();
    const auto existing = cache.find(key);
    if (existing != cache.end()) return existing->second;
    return cache.emplace(key, std::move(items)).first->second;
}

const std::vector<Item>& api_members_for(const std::string& class_name, char trigger) {
    const std::string key = "api:" + class_name + ":" + (trigger == ':' ? ":" : ".");
    auto& cache = item_cache();
    const auto existing = cache.find(key);
    if (existing != cache.end()) return existing->second;
    std::vector<Item> items;
    std::unordered_set<std::string> seen;
    for (const roblox_api::Member& member : roblox_api::members_of(class_name)) {
        if (trigger == ':' && member.kind != 'F') continue;
        if (trigger != ':' && member.kind == 'F') continue;
        if (!seen.insert(member.name).second) continue;
        Item item;
        item.label = member.name;
        item.detail = truncate(member.detail, 46);
        if (member.kind == 'F') {
            item.kind = "method";
            const bool no_args = member.detail.rfind("()", 0) == 0;
            item.insert = member.name + (no_args ? "()" : "($0)");
        } else if (member.kind == 'E') {
            item.kind = "event";
            item.insert = member.name;
        } else {
            item.kind = "property";
            item.insert = member.name;
        }
        items.push_back(std::move(item));
    }
    if (class_name == "DataModel" && trigger != ':') {
        for (const std::string& service : roblox_api::services()) {
            if (!seen.insert(service).second) continue;
            items.push_back(Item{service, "service", "service", service});
        }
    }
    return cache.emplace(key, std::move(items)).first->second;
}

const std::vector<Item>& enum_names() {
    auto& cache = item_cache();
    const auto existing = cache.find("enum:names");
    if (existing != cache.end()) return existing->second;
    std::vector<Item> items;
    for (const std::string& name : roblox_api::enums()) {
        items.push_back(Item{name, "enum", "Enum." + name, name});
    }
    return cache.emplace("enum:names", std::move(items)).first->second;
}

const std::vector<Item>& enum_items_for(const std::string& enum_name) {
    const std::string key = "enum:items:" + enum_name;
    auto& cache = item_cache();
    const auto existing = cache.find(key);
    if (existing != cache.end()) return existing->second;
    std::vector<Item> items;
    for (const std::string& item : roblox_api::enum_items(enum_name)) {
        items.push_back(Item{item, "enum", enum_name, item});
    }
    return cache.emplace(key, std::move(items)).first->second;
}

const std::vector<Item>& context_items(const std::string& context) {
    const std::string key = "ctx:" + context;
    auto& cache = item_cache();
    const auto existing = cache.find(key);
    if (existing != cache.end()) return existing->second;
    std::vector<Item> items;
    if (context == "service") {
        for (const std::string& name : roblox_api::services()) {
            items.push_back(Item{name, "service", "game:GetService", name});
        }
    } else if (context == "class") {
        for (const std::string& name : roblox_api::creatable_classes()) {
            items.push_back(Item{name, "class", "Instance.new", name});
        }
    }
    return cache.emplace(key, std::move(items)).first->second;
}

std::string resolve_class(const std::string& receiver, const std::string& document) {
    if (receiver == "game" || receiver == "Game") return "DataModel";
    if (receiver == "workspace" || receiver == "Workspace" || receiver == "game.Workspace") {
        return "Workspace";
    }
    if (receiver == "workspace.CurrentCamera" || receiver == "Workspace.CurrentCamera" ||
        receiver == "game.Workspace.CurrentCamera") {
        return "Camera";
    }
    if (receiver == "Players" || receiver == "game.Players") return "Players";
    if (receiver == "Players.LocalPlayer" || receiver == "game.Players.LocalPlayer") {
        return "Player";
    }
    if (!document.empty()) {
        const auto hints = type_hints(document);
        const auto it = hints.find(receiver);
        if (it != hints.end()) return it->second;
    }
    return {};
}

void skip_spaces(const std::string& line, size_t& at) {
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
}

bool read_ident(const std::string& line, size_t& at, std::string& out) {
    const size_t start = at;
    while (at < line.size() && is_word_char(line[at])) ++at;
    if (at == start) return false;
    out = line.substr(start, at - start);
    return true;
}

bool read_quoted(const std::string& line, size_t& at, std::string& out) {
    if (at >= line.size() || (line[at] != '"' && line[at] != '\'')) return false;
    const char quote = line[at++];
    const size_t close = line.find(quote, at);
    if (close == std::string::npos) return false;
    out = line.substr(at, close - at);
    at = close + 1;
    return true;
}

} // namespace

const std::vector<Item>& catalog() {
    static const std::vector<Item> items = {
        {"for loop", "snippet", "numeric for loop", "for i = 1, 10 do\n\t\nend"},
        {"for pairs", "snippet", "iterate a table", "for key, value in pairs(table) do\n\t\nend"},
        {"if block", "snippet", "condition block", "if condition then\n\t\nend"},
        {"function", "snippet", "local function", "local function name()\n\t\nend"},
        {"task.spawn", "snippet", "run a function in a new thread", "task.spawn(function()\n\t\nend)"},
        {"task.delay", "snippet", "run a function later", "task.delay(1, function()\n\t\nend)"},
        {"pcall", "snippet", "guarded call", "local ok, result = pcall(function()\n\t\nend)"},
        {"if", "keyword", "if condition then", "if "},
        {"then", "keyword", "", "then"},
        {"else", "keyword", "", "else"},
        {"elseif", "keyword", "", "elseif "},
        {"end", "keyword", "", "end"},
        {"for", "keyword", "", "for "},
        {"while", "keyword", "", "while "},
        {"do", "keyword", "", "do"},
        {"repeat", "keyword", "", "repeat"},
        {"until", "keyword", "", "until "},
        {"function", "keyword", "function name(args)", "function "},
        {"local", "keyword", "", "local "},
        {"return", "keyword", "", "return "},
        {"break", "keyword", "", "break"},
        {"continue", "keyword", "", "continue"},
        {"and", "keyword", "", "and"},
        {"or", "keyword", "", "or"},
        {"not", "keyword", "", "not "},
        {"true", "keyword", "", "true"},
        {"false", "keyword", "", "false"},
        {"nil", "keyword", "", "nil"},
        {"print", "global", "print(value)", "print()"},
        {"warn", "global", "warn(message)", "warn()"},
        {"task", "global", "task.wait / spawn / delay", "task."},
        {"game", "global", "the data model", "game:GetService(\"\")"},
        {"workspace", "global", "the 3D world", "workspace"},
        {"Instance", "global", "Instance.new(className)", "Instance.new(\"Part\")"},
        {"Vector3", "global", "Vector3.new(x, y, z)", "Vector3.new(0, 0, 0)"},
        {"CFrame", "global", "CFrame.new(x, y, z)", "CFrame.new(0, 0, 0)"},
        {"UDim2", "global", "UDim2.new(xs, xo, ys, yo)", "UDim2.new(0, 0, 0, 0)"},
        {"Color3", "global", "Color3.fromRGB(r, g, b)", "Color3.fromRGB(255, 255, 255)"},
        {"Enum", "global", "Enum.KeyCode", "Enum."},
        {"tick", "global", "seconds since the epoch", "tick()"},
        {"writefile", "helper", "writefile(name, text)", "writefile(\"\", \"\")"},
        {"readfile", "helper", "readfile(name)", "readfile(\"\")"},
        {"appendfile", "helper", "appendfile(name, text)", "appendfile(\"\", \"\")"},
        {"isfile", "helper", "isfile(name)", "isfile(\"\")"},
        {"listfiles", "helper", "listfiles(folder)", "listfiles(\"\")"},
        {"loadstring", "helper", "loadstring(source)", "loadstring(\"\")"},
        {"getgenv", "helper", "shared executor globals", "getgenv()"},
        {"setclipboard", "helper", "setclipboard(text)", "setclipboard(\"\")"},
        {"HttpGet", "helper", "HttpGet(url, headers)", "HttpGet(\"\")"},
        {"request", "helper", "request(options)", "request({Url = \"\"})"},
        {"cloneref", "helper", "cloneref(instance)", "cloneref()"},
        {"Vector2", "global", "Vector2.new(x, y)", "Vector2.new(0, 0)"},
        {"UDim", "global", "UDim.new(scale, offset)", "UDim.new(0, 0)"},
        {"BrickColor", "global", "BrickColor.new(name)", "BrickColor.new(\"Really red\")"},
        {"TweenInfo", "global", "TweenInfo.new(time, style)", "TweenInfo.new(1)"},
        {"Ray", "global", "Ray.new(origin, direction)", "Ray.new(Vector3.new(), Vector3.new(0, 0, -1))"},
        {"Random", "global", "Random.new(seed)", "Random.new()"},
        {"NumberRange", "global", "NumberRange.new(min, max)", "NumberRange.new(0, 1)"},
        {"coroutine", "global", "coroutine.create / wrap / resume", "coroutine."},
        {"debug", "global", "debug.info / traceback", "debug."},
    };
    return items;
}

Query parse_query(const std::string& line_before_cursor) {
    Query query;
    size_t end = line_before_cursor.size();
    size_t start = end;
    while (start > 0 && is_word_char(line_before_cursor[start - 1])) --start;
    query.prefix = line_before_cursor.substr(start, end - start);
    if (start > 0) {
        const char trigger = line_before_cursor[start - 1];
        if (trigger == ':' || trigger == '.') {
            size_t receiver_start = start - 1;
            while (receiver_start > 0 && is_word_char(line_before_cursor[receiver_start - 1])) {
                --receiver_start;
            }
            const std::string receiver =
                line_before_cursor.substr(receiver_start, start - 1 - receiver_start);
            if (!receiver.empty()) {
                query.trigger = trigger;
                query.receiver = receiver;
            }
        }
    }
    return query;
}

Query parse_line(const std::string& line_before_cursor) {
    Query query;
    size_t quote_pos = std::string::npos;
    char quote = 0;
    for (size_t i = line_before_cursor.size(); i > 0; --i) {
        const char c = line_before_cursor[i - 1];
        if (c == '"' || c == '\'') {
            quote_pos = i - 1;
            quote = c;
            break;
        }
    }
    if (quote_pos != std::string::npos) {
        bool closed = false;
        for (size_t i = quote_pos + 1; i < line_before_cursor.size(); ++i) {
            if (line_before_cursor[i] == quote) {
                closed = true;
                break;
            }
        }
        if (!closed) {
            std::string before = line_before_cursor.substr(0, quote_pos);
            while (!before.empty() && (before.back() == ' ' || before.back() == '\t')) before.pop_back();
            const auto ends_with = [&](const char* suffix) {
                const size_t length = std::strlen(suffix);
                return before.size() >= length &&
                       before.compare(before.size() - length, length, suffix) == 0;
            };
            if (ends_with("GetService(")) {
                query.context = "service";
                query.prefix = line_before_cursor.substr(quote_pos + 1);
                return query;
            }
            if (ends_with("Instance.new(") || ends_with("Instance(")) {
                query.context = "class";
                query.prefix = line_before_cursor.substr(quote_pos + 1);
                return query;
            }
        }
    }

    const size_t end = line_before_cursor.size();
    size_t start = end;
    while (start > 0 && is_word_char(line_before_cursor[start - 1])) --start;
    query.prefix = line_before_cursor.substr(start, end - start);
    if (start > 0 && (line_before_cursor[start - 1] == '.' || line_before_cursor[start - 1] == ':')) {
        const char trigger = line_before_cursor[start - 1];
        std::string receiver;
        size_t seg_end = start - 1;
        char chain = 0;
        while (seg_end > 0) {
            size_t seg_start = seg_end;
            while (seg_start > 0 && is_word_char(line_before_cursor[seg_start - 1])) --seg_start;
            if (seg_start == seg_end) break;
            const std::string segment = line_before_cursor.substr(seg_start, seg_end - seg_start);
            receiver = receiver.empty() ? segment : segment + std::string(1, chain) + receiver;
            if (seg_start >= 1 &&
                (line_before_cursor[seg_start - 1] == '.' || line_before_cursor[seg_start - 1] == ':')) {
                chain = line_before_cursor[seg_start - 1];
                seg_end = seg_start - 1;
            } else {
                break;
            }
        }
        if (!receiver.empty()) {
            query.trigger = trigger;
            query.receiver = receiver;
        }
    }
    return query;
}

std::map<std::string, std::string> type_hints(const std::string& document) {
    std::map<std::string, std::string> hints;
    size_t pos = 0;
    while (pos < document.size()) {
        size_t end = document.find('\n', pos);
        if (end == std::string::npos) end = document.size();
        std::string line = document.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t at = 0;
        skip_spaces(line, at);
        if (starts_with(line, at, "local") && (at + 5 >= line.size() || !is_word_char(line[at + 5]))) {
            at += 5;
            skip_spaces(line, at);
        }
        std::string name;
        if (!read_ident(line, at, name)) continue;
        skip_spaces(line, at);
        if (at < line.size() && line[at] == ':') {
            ++at;
            skip_spaces(line, at);
            std::string type;
            if (read_ident(line, at, type) && roblox_api::is_class(type)) hints[name] = type;
            continue;
        }
        if (at >= line.size() || line[at] != '=') continue;
        ++at;
        skip_spaces(line, at);

        if (starts_with(line, at, "Instance.new") || starts_with(line, at, "Instance")) {
            size_t cursor = at + (starts_with(line, at, "Instance.new") ? 12 : 8);
            skip_spaces(line, cursor);
            if (cursor < line.size() && line[cursor] == '(') {
                ++cursor;
                skip_spaces(line, cursor);
                std::string cls;
                if (read_quoted(line, cursor, cls) && roblox_api::is_class(cls)) hints[name] = cls;
            }
            continue;
        }

        size_t cursor = std::string::npos;
        if (starts_with(line, at, "game:GetService") || starts_with(line, at, "game.GetService")) {
            cursor = at + 15;
        } else if (starts_with(line, at, "GetService")) {
            cursor = at + 10;
        }
        if (cursor != std::string::npos) {
            skip_spaces(line, cursor);
            if (cursor < line.size() && line[cursor] == '(') {
                ++cursor;
                skip_spaces(line, cursor);
                std::string service;
                if (read_quoted(line, cursor, service)) {
                    if (roblox_api::is_class(service)) hints[name] = service;
                    skip_spaces(line, cursor);
                    if (cursor < line.size() && line[cursor] == ')') ++cursor;
                    skip_spaces(line, cursor);
                    if (starts_with(line, cursor, ".LocalPlayer")) hints[name] = "Player";
                    else if (starts_with(line, cursor, ".CurrentCamera")) hints[name] = "Camera";
                }
            }
            continue;
        }

        if (starts_with(line, at, "workspace") || starts_with(line, at, "Workspace")) {
            const size_t after = at + 9;
            if (starts_with(line, after, ".CurrentCamera")) {
                hints[name] = "Camera";
            } else if (after >= line.size() || !is_word_char(line[after])) {
                hints[name] = "Workspace";
            } else if (line[after] == '.' || line[after] == ':') {
                hints[name] = "Workspace";
            }
            continue;
        }
        if (starts_with(line, at, "game.Workspace")) {
            if (starts_with(line, at + 14, ".CurrentCamera")) hints[name] = "Camera";
            else hints[name] = "Workspace";
            continue;
        }
        if (starts_with(line, at, "Players.LocalPlayer")) {
            hints[name] = "Player";
            continue;
        }
    }
    return hints;
}

std::vector<const Item*> filter_query(const Query& query, const std::string& prefix, size_t limit,
                                      const std::string& document) {
    std::vector<const Item*> candidates;
    std::unordered_set<std::string> seen;
    const auto add = [&](const Item& item) {
        if (!seen.insert(item.label).second) return;
        candidates.push_back(&item);
    };
    const auto add_list = [&](const std::vector<Item>& items) {
        for (const Item& item : items) add(item);
    };

    if (!query.context.empty()) {
        add_list(context_items(query.context));
    } else if (query.trigger == ':' || query.trigger == '.') {
        const auto& curated = members();
        const auto curated_it = curated.find(query.receiver + query.trigger);
        if (curated_it != curated.end()) add_list(curated_it->second);
        if (query.trigger == '.') {
            const auto& library = library_members();
            const auto library_it = library.find(query.receiver + ".");
            if (library_it != library.end()) add_list(library_it->second);
            if (query.receiver == "Enum") add_list(enum_names());
            if (query.receiver.rfind("Enum.", 0) == 0) {
                add_list(enum_items_for(query.receiver.substr(5)));
            }
        }
        const std::string class_name = resolve_class(query.receiver, document);
        if (!class_name.empty()) add_list(api_members_for(class_name, query.trigger));
    } else {
        add_list(catalog());
    }

    const std::string needle = lower(prefix);
    std::vector<const Item*> ranked;
    std::vector<const Item*> contained;
    for (const Item* item : candidates) {
        const std::string label = lower(item->label);
        if (needle.empty()) {
            ranked.push_back(item);
            continue;
        }
        if (label.rfind(needle, 0) == 0) {
            ranked.push_back(item);
        } else if (label.find(needle) != std::string::npos) {
            contained.push_back(item);
        }
    }
    ranked.insert(ranked.end(), contained.begin(), contained.end());
    if (ranked.size() > limit) ranked.resize(limit);
    return ranked;
}

std::vector<const Item*> filter(char trigger, const std::string& receiver, const std::string& prefix,
                                size_t limit) {
    Query query;
    query.trigger = trigger;
    query.receiver = receiver;
    query.prefix = prefix;
    return filter_query(query, prefix, limit, "");
}

std::vector<const Item*> suggest(const std::string& line_before_cursor, size_t limit) {
    const Query query = parse_line(line_before_cursor);
    return filter_query(query, query.prefix, limit, "");
}

std::vector<const Item*> suggest_in_text(const std::string& document, size_t cursor, size_t limit) {
    if (cursor > document.size()) cursor = document.size();
    size_t begin = 0;
    if (cursor > 0) {
        const size_t newline = document.rfind('\n', cursor - 1);
        if (newline != std::string::npos) begin = newline + 1;
    }
    const std::string line = document.substr(begin, cursor - begin);
    const Query query = parse_line(line);
    return filter_query(query, query.prefix, limit, document);
}

Replacement apply(const std::string& text, size_t cursor, size_t erase, const Item& item) {
    Replacement result;
    if (cursor > text.size()) return result;
    if (erase > cursor) erase = cursor;
    std::string insert = item.insert;
    size_t caret = insert.size();
    const size_t marker = insert.find("$0");
    if (marker != std::string::npos) {
        insert.erase(marker, 2);
        caret = marker;
    }
    result.text = text.substr(0, cursor - erase) + insert + text.substr(cursor);
    result.cursor = cursor - erase + caret;
    result.replaced = erase;
    result.ok = true;
    return result;
}

Replacement close_call_string(const std::string& text, size_t cursor, char quote) {
    Replacement result;
    if (cursor > text.size()) return result;
    std::string out = text;
    size_t at = cursor;
    if (quote != 0) {
        if (at >= out.size() || out[at] != quote) {
            out.insert(at, 1, quote);
            ++at;
        } else {
            ++at;
        }
        size_t look = at;
        while (look < out.size() && (out[look] == ' ' || out[look] == '\t')) ++look;
        if (look >= out.size() || out[look] == '\n' || out[look] == '\r') {
            out.insert(at, 1, ')');
            ++at;
        } else if (out[look] == ')') {
            at = look + 1;
        }
    }
    result.text = std::move(out);
    result.cursor = at;
    result.ok = true;
    return result;
}

} // namespace cae::complete
