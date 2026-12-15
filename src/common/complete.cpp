#include "common/complete.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace cae::complete {

namespace {

std::string lower(std::string value) {
    for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

bool is_word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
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

std::vector<const Item*> filter(char trigger, const std::string& receiver, const std::string& prefix,
                                size_t limit) {
    std::vector<const Item*> candidates;
    if (trigger == ':' || trigger == '.') {
        const auto& table = members();
        const auto it = table.find(receiver + trigger);
        if (it == table.end()) return {};
        candidates.reserve(it->second.size());
        for (const auto& item : it->second) candidates.push_back(&item);
    } else {
        for (const auto& item : catalog()) candidates.push_back(&item);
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

std::vector<const Item*> suggest(const std::string& line_before_cursor, size_t limit) {
    const Query query = parse_query(line_before_cursor);
    return filter(query.trigger, query.receiver, query.prefix, limit);
}

Replacement apply(const std::string& text, size_t cursor, size_t erase, const Item& item) {
    Replacement result;
    if (cursor > text.size()) return result;
    if (erase > cursor) erase = cursor;
    result.text = text.substr(0, cursor - erase) + item.insert + text.substr(cursor);
    result.cursor = cursor - erase + item.insert.size();
    result.replaced = erase;
    result.ok = true;
    return result;
}

} // namespace cae::complete
