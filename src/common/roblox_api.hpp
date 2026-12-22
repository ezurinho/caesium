#pragma once

#include <string>
#include <vector>

namespace cae::roblox_api {

// One scriptable member of a Roblox class, read from the API dump.
struct Member {
    std::string name;
    char kind = 'P'; // 'F' function, 'P' property, 'E' event
    std::string detail;
};

// Class names tagged Service in the dump, sorted. These are the names
// game:GetService accepts.
const std::vector<std::string>& services();

// Class names Instance.new accepts, sorted.
const std::vector<std::string>& creatable_classes();

// Enum type names, sorted.
const std::vector<std::string>& enums();

// Items of one enum, in dump order. Empty when the enum is unknown.
const std::vector<std::string>& enum_items(const std::string& enum_name);

bool is_class(const std::string& class_name);
bool is_service(const std::string& class_name);
bool is_creatable(const std::string& class_name);
bool is_enum(const std::string& enum_name);

// Every member of the class and its superclasses, sorted by name. A child
// member with the same name wins over the parent one. Empty for unknown
// classes.
const std::vector<Member>& members_of(const std::string& class_name);

} // namespace cae::roblox_api
