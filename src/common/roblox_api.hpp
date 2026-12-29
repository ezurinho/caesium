#pragma once

#include <string>
#include <vector>

namespace cae::roblox_api {

// One scriptable member of a Roblox class, read from the API dump.
struct Member {
    std::string name;
    char kind = 'P'; // 'F' function, 'P' property, 'E' event
    std::string detail;
    bool deprecated = false;
    bool read_only = false;
};

// Every class name in the dump, sorted.
const std::vector<std::string>& classes();

// Class names tagged Service in the dump, sorted. These are the names
// game:GetService accepts.
const std::vector<std::string>& services();

// Class names Instance.new accepts, sorted.
const std::vector<std::string>& creatable_classes();

// Enum type names, sorted.
const std::vector<std::string>& enums();

// Items of one enum, in dump order. Empty when the enum is unknown.
const std::vector<std::string>& enum_items(const std::string& enum_name);

// True when the enum item exists and the dump marks it deprecated.
bool is_deprecated_enum_item(const std::string& enum_name, const std::string& item);

bool is_class(const std::string& class_name);
bool is_service(const std::string& class_name);
bool is_creatable(const std::string& class_name);
bool is_enum(const std::string& enum_name);

// True when class_name is base or a subclass of base.
bool is_a(const std::string& class_name, const std::string& base);

// Superclass name in the dump; empty for root classes and unknown classes.
const std::string& superclass_of(const std::string& class_name);

// Every member of the class and its superclasses, sorted by name. A child
// member with the same name wins over the parent one. Empty for unknown
// classes. Deprecated members are left out so completion stays current.
const std::vector<Member>& members_of(const std::string& class_name);

// Same as members_of but keeps deprecated members, with their flag set.
const std::vector<Member>& all_members_of(const std::string& class_name);

// Every member of the class, its superclasses and every subclass, with
// deprecated members included. Used when the class is a lower bound (a type
// annotation or a FindFirstChild result): a member is valid if any subclass
// declares it.
const std::vector<Member>& all_members_with_subclasses(const std::string& class_name);

} // namespace cae::roblox_api
