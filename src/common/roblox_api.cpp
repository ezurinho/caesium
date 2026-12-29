#include "common/roblox_api.hpp"

#include "common/roblox_api_data.hpp"

#include <algorithm>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace cae::roblox_api {

namespace {

struct ClassInfo {
    std::string superclass;
    bool service = false;
    bool creatable = false;
};

struct Database {
    std::unordered_map<std::string, ClassInfo> classes;
    std::unordered_map<std::string, std::vector<Member>> own;
    std::unordered_map<std::string, std::vector<Member>> own_deprecated;
    std::unordered_map<std::string, std::vector<Member>> own_hidden;
    std::unordered_map<std::string, std::vector<std::string>> enum_items;
    std::vector<std::string> class_list;
    std::vector<std::string> services;
    std::vector<std::string> creatable;
    std::vector<std::string> enums;
    mutable std::unordered_map<std::string, std::vector<Member>> cache;
    mutable std::unordered_map<std::string, std::vector<Member>> all_cache;
    mutable std::unordered_map<std::string, std::vector<Member>> sub_cache;
};

std::vector<std::string_view> split(std::string_view line, char sep) {
    std::vector<std::string_view> parts;
    size_t start = 0;
    while (true) {
        const size_t at = line.find(sep, start);
        if (at == std::string_view::npos) {
            parts.push_back(line.substr(start));
            break;
        }
        parts.push_back(line.substr(start, at - start));
        start = at + 1;
    }
    return parts;
}

Database build() {
    Database db;
    int section = 0; // 1 classes, 2 members, 3 enums, 4 deprecated, 5 hidden
    for (int chunk = 0; chunk < data::kChunkCount; ++chunk) {
        std::string_view text(data::kChunks[chunk]);
        size_t start = 0;
        while (start < text.size()) {
            size_t end = text.find('\n', start);
            if (end == std::string_view::npos) end = text.size();
            const std::string_view line = text.substr(start, end - start);
            start = end + 1;
            if (line.empty()) continue;
            if (line == "#classes") {
                section = 1;
                continue;
            }
            if (line == "#members") {
                section = 2;
                continue;
            }
            if (line == "#enums") {
                section = 3;
                continue;
            }
            if (line == "#deprecated") {
                section = 4;
                continue;
            }
            if (line == "#hidden") {
                section = 5;
                continue;
            }
            const auto parts = split(line, '|');
            if (section == 1 && parts.size() >= 3) {
                ClassInfo info;
                info.superclass = std::string(parts[1]);
                const std::string_view flags = parts[2];
                info.service = flags.find('s') != std::string_view::npos;
                info.creatable = flags.find('c') != std::string_view::npos;
                const std::string name(parts[0]);
                if (info.service) db.services.push_back(name);
                if (info.creatable) db.creatable.push_back(name);
                db.class_list.push_back(name);
                db.classes[name] = std::move(info);
            } else if ((section == 2 || section == 4 || section == 5) && parts.size() >= 4) {
                Member member;
                member.name = std::string(parts[1]);
                member.kind = parts[2].empty() ? 'P' : parts[2][0];
                member.detail = std::string(parts[3]);
                member.deprecated = section == 4;
                const std::string owner(parts[0]);
                if (section == 4) {
                    db.own_deprecated[owner].push_back(std::move(member));
                } else if (section == 5) {
                    db.own_hidden[owner].push_back(std::move(member));
                } else {
                    db.own[owner].push_back(std::move(member));
                }
            } else if (section == 3 && parts.size() >= 2) {
                std::vector<std::string> items;
                for (const std::string_view item : split(parts[1], ',')) {
                    if (!item.empty()) items.emplace_back(item);
                }
                const std::string name(parts[0]);
                db.enums.push_back(name);
                db.enum_items[name] = std::move(items);
            }
        }
    }
    std::sort(db.class_list.begin(), db.class_list.end());
    std::sort(db.services.begin(), db.services.end());
    std::sort(db.creatable.begin(), db.creatable.end());
    std::sort(db.enums.begin(), db.enums.end());
    auto by_name = [](const Member& left, const Member& right) { return left.name < right.name; };
    for (auto& entry : db.own) std::sort(entry.second.begin(), entry.second.end(), by_name);
    for (auto& entry : db.own_deprecated) std::sort(entry.second.begin(), entry.second.end(), by_name);
    for (auto& entry : db.own_hidden) std::sort(entry.second.begin(), entry.second.end(), by_name);
    return db;
}

const Database& database() {
    static const Database db = build();
    return db;
}

} // namespace

const std::vector<std::string>& classes() { return database().class_list; }

const std::vector<std::string>& services() { return database().services; }

const std::vector<std::string>& creatable_classes() { return database().creatable; }

const std::vector<std::string>& enums() { return database().enums; }

const std::vector<std::string>& enum_items(const std::string& enum_name) {
    static const std::vector<std::string> empty;
    const auto& items = database().enum_items;
    const auto it = items.find(enum_name);
    return it == items.end() ? empty : it->second;
}

bool is_class(const std::string& class_name) {
    const auto& classes = database().classes;
    return classes.find(class_name) != classes.end();
}

bool is_service(const std::string& class_name) {
    const auto& classes = database().classes;
    const auto it = classes.find(class_name);
    return it != classes.end() && it->second.service;
}

bool is_creatable(const std::string& class_name) {
    const auto& classes = database().classes;
    const auto it = classes.find(class_name);
    return it != classes.end() && it->second.creatable;
}

bool is_enum(const std::string& enum_name) {
    const auto& items = database().enum_items;
    return items.find(enum_name) != items.end();
}

bool is_a(const std::string& class_name, const std::string& base) {
    const Database& db = database();
    std::string current = class_name;
    std::unordered_set<std::string> visited;
    while (!current.empty() && visited.insert(current).second) {
        if (current == base) return true;
        const auto cls = db.classes.find(current);
        if (cls == db.classes.end()) break;
        current = cls->second.superclass;
    }
    return false;
}

const std::vector<Member>& members_of(const std::string& class_name) {
    static const std::vector<Member> empty;
    const Database& db = database();
    const auto cached = db.cache.find(class_name);
    if (cached != db.cache.end()) return cached->second;
    if (db.classes.find(class_name) == db.classes.end()) return empty;

    std::vector<Member> members;
    std::unordered_set<std::string> seen;
    std::string current = class_name;
    std::unordered_set<std::string> visited;
    while (!current.empty() && visited.insert(current).second) {
        const auto own = db.own.find(current);
        if (own != db.own.end()) {
            for (const Member& member : own->second) {
                if (seen.insert(member.name).second) members.push_back(member);
            }
        }
        const auto cls = db.classes.find(current);
        if (cls == db.classes.end()) break;
        current = cls->second.superclass;
    }
    std::sort(members.begin(), members.end(),
              [](const Member& left, const Member& right) { return left.name < right.name; });
    const auto inserted = db.cache.emplace(class_name, std::move(members));
    return inserted.first->second;
}

const std::vector<Member>& all_members_of(const std::string& class_name) {
    static const std::vector<Member> empty;
    const Database& db = database();
    const auto cached = db.all_cache.find(class_name);
    if (cached != db.all_cache.end()) return cached->second;
    if (db.classes.find(class_name) == db.classes.end()) return empty;

    std::vector<Member> members;
    std::unordered_set<std::string> seen;
    std::string current = class_name;
    std::unordered_set<std::string> visited;
    while (!current.empty() && visited.insert(current).second) {
        for (const auto* table : {&db.own, &db.own_hidden, &db.own_deprecated}) {
            const auto own = table->find(current);
            if (own == table->end()) continue;
            for (const Member& member : own->second) {
                if (seen.insert(member.name).second) members.push_back(member);
            }
        }
        const auto cls = db.classes.find(current);
        if (cls == db.classes.end()) break;
        current = cls->second.superclass;
    }
    std::sort(members.begin(), members.end(),
              [](const Member& left, const Member& right) { return left.name < right.name; });
    const auto inserted = db.all_cache.emplace(class_name, std::move(members));
    return inserted.first->second;
}

const std::vector<Member>& all_members_with_subclasses(const std::string& class_name) {
    static const std::vector<Member> empty;
    const Database& db = database();
    const auto cached = db.sub_cache.find(class_name);
    if (cached != db.sub_cache.end()) return cached->second;
    if (db.classes.find(class_name) == db.classes.end()) return empty;

    std::vector<Member> members;
    std::unordered_set<std::string> seen;
    auto merge = [&](const std::string& name) {
        for (const Member& member : all_members_of(name)) {
            if (seen.insert(member.name).second) members.push_back(member);
        }
    };
    merge(class_name);
    for (const std::string& name : db.class_list) {
        if (name != class_name && is_a(name, class_name)) merge(name);
    }
    std::sort(members.begin(), members.end(),
              [](const Member& left, const Member& right) { return left.name < right.name; });
    const auto inserted = db.sub_cache.emplace(class_name, std::move(members));
    return inserted.first->second;
}

} // namespace cae::roblox_api
