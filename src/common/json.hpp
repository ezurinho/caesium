#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cae::json {

// Small JSON value used by the updater, settings and the signature database.
// It is deliberately strict: one root value, no trailing data, bounded depth.
class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Value();
    Value(std::nullptr_t);
    Value(bool value);
    Value(double value);
    Value(int value);
    Value(std::string value);
    Value(const char* value);
    Value(const Value& other);
    Value(Value&& other) noexcept;
    Value& operator=(const Value& other);
    Value& operator=(Value&& other) noexcept;
    ~Value();

    static Value array();
    static Value object();

    Type type() const;
    bool is_null() const;
    bool is_bool() const;
    bool is_number() const;
    bool is_string() const;
    bool is_array() const;
    bool is_object() const;

    bool as_bool(bool fallback = false) const;
    double as_number(double fallback = 0.0) const;
    std::string as_string(std::string fallback = {}) const;

    const std::vector<Value>& items() const;
    std::vector<Value>& items();
    const std::vector<std::pair<std::string, Value>>& fields() const;
    std::vector<std::pair<std::string, Value>>& fields();

    Value& operator[](std::string_view key);
    const Value* find(std::string_view key) const;
    void set(std::string_view key, Value value);
    void erase(std::string_view key);
    void push_back(Value value);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::optional<Value> parse(std::string_view text, std::string& error);
std::string dump(const Value& value, bool pretty = false);

} // namespace cae::json
